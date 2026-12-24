// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_export_payload.hpp>

#include <limits>
#include <utility>

namespace cx::model::capnp::rpc::standard {

namespace {

Error make_error(ErrorCode code, const char* message) {
    return Error{code, message};
}

} // namespace

PayloadExporter::PayloadExporter(CapabilityRefs& references)
    : PayloadExporter(references, Limits{}) {}

PayloadExporter::PayloadExporter(CapabilityRefs& references, Limits limits)
    : references_(references),
      limits_(limits),
      next_wire_id_(limits.first_wire_id) {}

PayloadExporter::~PayloadExporter() {
    close();
}

std::expected<Payload, Error> PayloadExporter::export_payload(
    std::uint32_t question,
    ::cx::Buffer content,
    std::span<const CapabilityId> capabilities) {
    std::vector<RequestEntry> entries;
    entries.reserve(capabilities.size());
    for (const auto capability : capabilities) {
        entries.push_back(RequestEntry{capability, std::nullopt});
    }
    return export_entries(question, std::move(content), false, entries);
}

std::expected<Payload, Error> PayloadExporter::export_payload_with_ids(
    std::uint32_t question,
    ::cx::Buffer content,
    std::span<const ExplicitBinding> capabilities) {
    std::vector<RequestEntry> entries;
    entries.reserve(capabilities.size());
    for (const auto& binding : capabilities) {
        entries.push_back(RequestEntry{binding.capability, binding.wire_id});
    }
    return export_entries(question, std::move(content), false, entries);
}

std::expected<Payload, Error> PayloadExporter::export_capability_payload(
    std::uint32_t question,
    CapabilityId capability) {
    const RequestEntry entry{capability, std::nullopt};
    return export_entries(question, ::cx::Buffer{}, true, std::span<const RequestEntry>(&entry, 1));
}

std::expected<Payload, Error> PayloadExporter::export_capability_payload_with_id(
    std::uint32_t question,
    ExplicitBinding binding) {
    const RequestEntry entry{binding.capability, binding.wire_id};
    return export_entries(question, ::cx::Buffer{}, true, std::span<const RequestEntry>(&entry, 1));
}

std::expected<Payload, Error> PayloadExporter::export_entries(
    std::uint32_t question,
    ::cx::Buffer content,
    bool content_is_capability,
    std::span<const RequestEntry> entries) {
    if (closed_ || references_.closed()) {
        return std::unexpected(make_error(ErrorCode::closed, "Payload exporter is closed"));
    }
    if (pending_questions_.contains(question)) {
        return std::unexpected(make_error(
            ErrorCode::failed, "Question already has pending exported capabilities"));
    }
    if (entries.empty()) {
        if (content_is_capability) {
            return std::unexpected(make_error(
                ErrorCode::invalid_capability, "Capability payload requires a capability"));
        }
        Payload payload;
        payload.content = std::move(content);
        payload.content_is_capability = false;
        payload.capability_index = 0;
        return payload;
    }

    std::vector<AcquiredRef> acquired;
    acquired.reserve(entries.size());
    const RemoteCapabilityId saved_next_wire_id = next_wire_id_;
    bool committed = false;

    struct TransactionGuard {
        PayloadExporter& owner;
        const std::vector<AcquiredRef>& acquired;
        RemoteCapabilityId saved_next_wire_id;
        bool& committed;
        ~TransactionGuard() {
            if (!committed) {
                owner.rollback_acquired(acquired, saved_next_wire_id);
            }
        }
    } guard{*this, acquired, saved_next_wire_id, committed};

    for (const auto& entry : entries) {
        auto result = acquire_export(entry.capability, entry.explicit_wire_id);
        if (!result) {
            return std::unexpected(result.error());
        }
        acquired.push_back(*result);
    }

    Payload payload;
    payload.content = std::move(content);
    payload.content_is_capability = content_is_capability;
    payload.capability_index = 0;
    payload.capabilities.reserve(acquired.size());
    for (const auto& item : acquired) {
        CapabilityDescriptor descriptor;
        descriptor.kind = CapabilityKind::sender_hosted;
        descriptor.id = item.ref.id;
        payload.capabilities.push_back(std::move(descriptor));
    }

    std::vector<PendingRef> pending;
    for (const auto& item : acquired) {
        bool merged = false;
        for (auto& existing : pending) {
            if (existing.ref == item.ref) {
                ++existing.count;
                merged = true;
                break;
            }
        }
        if (!merged) {
            pending.push_back(PendingRef{item.ref, item.capability, 1});
        }
    }
    pending_questions_.emplace(question, std::move(pending));
    committed = true;
    return payload;
}

std::expected<PayloadExporter::AcquiredRef, Error> PayloadExporter::acquire_export(
    CapabilityId capability,
    std::optional<RemoteCapabilityId> explicit_wire_id) {
    if (auto it = exports_by_capability_.find(capability); it != exports_by_capability_.end()) {
        auto resolved = references_.resolve(it->second);
        if (resolved && *resolved == capability) {
            if (explicit_wire_id && *explicit_wire_id != it->second.id) {
                return std::unexpected(make_error(
                    ErrorCode::invalid_capability,
                    "Capability is already exported under a different wire ID"));
            }
            auto retained = references_.retain(it->second, 1);
            if (!retained) {
                return std::unexpected(retained.error());
            }
            return AcquiredRef{it->second, capability, false};
        }
        if (!resolved && resolved.error().code == ErrorCode::closed) {
            return std::unexpected(resolved.error());
        }
        exports_by_capability_.erase(it);
    }

    RemoteCapabilityId wire_id = 0;
    if (explicit_wire_id) {
        auto existing = references_.lookup(ReferenceDirection::export_, *explicit_wire_id);
        if (existing) {
            auto resolved = references_.resolve(*existing);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            if (*resolved != capability) {
                return std::unexpected(make_error(
                    ErrorCode::invalid_capability,
                    "Wire ID is already bound to a different capability"));
            }
            auto retained = references_.retain(*existing, 1);
            if (!retained) {
                return std::unexpected(retained.error());
            }
            exports_by_capability_.emplace(capability, *existing);
            return AcquiredRef{*existing, capability, true};
        }
        if (existing.error().code == ErrorCode::closed) {
            return std::unexpected(existing.error());
        }
        wire_id = *explicit_wire_id;
    } else {
        auto allocated = allocate_wire_id();
        if (!allocated) {
            return std::unexpected(allocated.error());
        }
        wire_id = *allocated;
    }

    auto exported = references_.export_capability(wire_id, capability, 1);
    if (!exported) {
        return std::unexpected(exported.error());
    }
    exports_by_capability_.emplace(capability, *exported);
    return AcquiredRef{*exported, capability, true};
}

std::expected<RemoteCapabilityId, Error> PayloadExporter::allocate_wire_id() {
    constexpr RemoteCapabilityId max_id = std::numeric_limits<RemoteCapabilityId>::max();
    const auto advance = [this](RemoteCapabilityId id) -> RemoteCapabilityId {
        if (id == max_id) {
            return limits_.first_wire_id == max_id ? 0 : limits_.first_wire_id;
        }
        return static_cast<RemoteCapabilityId>(id + 1);
    };

    const std::size_t max_probes = references_.export_count() + 1;
    RemoteCapabilityId candidate = next_wire_id_;
    for (std::size_t probed = 0; probed < max_probes; ++probed) {
        auto existing = references_.lookup(ReferenceDirection::export_, candidate);
        if (!existing) {
            if (existing.error().code == ErrorCode::closed) {
                return std::unexpected(existing.error());
            }
            next_wire_id_ = advance(candidate);
            return candidate;
        }
        candidate = advance(candidate);
    }
    return std::unexpected(make_error(ErrorCode::limit, "No available wire IDs for export"));
}

void PayloadExporter::rollback_acquired(
    const std::vector<AcquiredRef>& acquired,
    RemoteCapabilityId saved_next_wire_id) noexcept {
    for (std::size_t i = acquired.size(); i > 0; --i) {
        const auto& item = acquired[i - 1];
        if (!references_.closed()) {
            (void)references_.release(item.ref, 1);
        }
        if (item.created_mapping) {
            auto it = exports_by_capability_.find(item.capability);
            if (it != exports_by_capability_.end() && it->second == item.ref) {
                exports_by_capability_.erase(it);
            }
        }
    }
    next_wire_id_ = saved_next_wire_id;
}

std::expected<void, Error> PayloadExporter::finish(const Finish& message) {
    if (closed_ || references_.closed()) {
        return std::unexpected(make_error(ErrorCode::closed, "Payload exporter is closed"));
    }
    auto it = pending_questions_.find(message.question);
    if (it == pending_questions_.end()) {
        return {};
    }
    auto pending = std::move(it->second);
    pending_questions_.erase(it);

    if (!message.release_result_caps) {
        return {};
    }

    std::optional<Error> first_error;
    for (const auto& entry : pending) {
        auto released = references_.release(entry.ref, entry.count);
        if (!released && !first_error) {
            first_error = released.error();
        }
        auto mapped = exports_by_capability_.find(entry.capability);
        if (mapped != exports_by_capability_.end() && mapped->second == entry.ref) {
            if (!references_.reference_count(entry.ref)) {
                exports_by_capability_.erase(mapped);
            }
        }
    }
    if (first_error) {
        return std::unexpected(*first_error);
    }
    return {};
}

void PayloadExporter::close() noexcept {
    if (closed_) return;
    closed_ = true;
    if (!references_.closed()) {
        for (const auto& [question, entries] : pending_questions_) {
            (void)question;
            for (const auto& entry : entries) {
                (void)references_.release(entry.ref, entry.count);
            }
        }
    }
    pending_questions_.clear();
    exports_by_capability_.clear();
}

std::expected<RemoteCapabilityRef, Error> PayloadExporter::lookup_export(
    CapabilityId capability) const {
    if (closed_ || references_.closed()) {
        return std::unexpected(make_error(ErrorCode::closed, "Payload exporter is closed"));
    }
    auto it = exports_by_capability_.find(capability);
    if (it == exports_by_capability_.end()) {
        return std::unexpected(make_error(ErrorCode::invalid_capability, "Capability is not exported"));
    }
    auto resolved = references_.resolve(it->second);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    if (*resolved != capability) {
        return std::unexpected(make_error(ErrorCode::invalid_capability, "Exported capability mismatch"));
    }
    return it->second;
}

} // namespace cx::model::capnp::rpc::standard
