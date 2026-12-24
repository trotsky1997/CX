// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_refs.hpp>

#include <limits>

namespace cx::model::capnp::rpc {
namespace {
Error refs_error(ErrorCode code, const char* message) {
    return Error{code, message};
}
}

CapabilityRefs::CapabilityRefs(CapabilityTable& table, std::size_t max_imports,
                               std::size_t max_exports)
    : table_(table), max_imports_(max_imports), max_exports_(max_exports) {}

CapabilityRefs::~CapabilityRefs() { close(); }

CapabilityRefs::Entries* CapabilityRefs::entries(ReferenceDirection direction) noexcept {
    switch (direction) {
    case ReferenceDirection::import_: return &imports_;
    case ReferenceDirection::export_: return &exports_;
    }
    return nullptr;
}

const CapabilityRefs::Entries* CapabilityRefs::entries(ReferenceDirection direction) const noexcept {
    switch (direction) {
    case ReferenceDirection::import_: return &imports_;
    case ReferenceDirection::export_: return &exports_;
    }
    return nullptr;
}

std::expected<RemoteCapabilityRef, Error> CapabilityRefs::bind(
    ReferenceDirection direction, RemoteCapabilityId id, CapabilityId capability,
    std::size_t count) {
    if (closed_ || table_.closed())
        return std::unexpected(refs_error(ErrorCode::closed, "Capability references are closed"));
    auto* map = entries(direction);
    if (!map || count == 0)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Invalid direction or reference count"));
    if (map->contains(id))
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Capability ID is already bound"));
    const auto capacity = direction == ReferenceDirection::import_ ? max_imports_ : max_exports_;
    if (map->size() >= capacity || next_generation_ == 0)
        return std::unexpected(refs_error(ErrorCode::limit, "Capability reference table is full"));

    // Allocate the map entry before acquiring the table reference so an
    // allocation exception cannot leak a retained capability.
    const auto generation = next_generation_;
    auto [it, inserted] = map->emplace(id, Entry{capability, generation, count});
    if (!inserted)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Capability ID is already bound"));
    auto retained = table_.retain(capability);
    if (!retained) {
        map->erase(it);
        return std::unexpected(retained.error());
    }
    ++next_generation_; // Wrap to zero permanently prevents further bindings.
    return RemoteCapabilityRef{id, generation, direction};
}

std::expected<RemoteCapabilityRef, Error> CapabilityRefs::import_capability(
    RemoteCapabilityId id, CapabilityId capability, std::size_t count) {
    return bind(ReferenceDirection::import_, id, capability, count);
}

std::expected<RemoteCapabilityRef, Error> CapabilityRefs::export_capability(
    RemoteCapabilityId id, CapabilityId capability, std::size_t count) {
    return bind(ReferenceDirection::export_, id, capability, count);
}

std::expected<RemoteCapabilityRef, Error> CapabilityRefs::lookup(
    ReferenceDirection direction, RemoteCapabilityId id) const {
    if (closed_ || table_.closed())
        return std::unexpected(refs_error(ErrorCode::closed, "Capability references are closed"));
    const auto* map = entries(direction);
    if (!map)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Invalid reference direction"));
    const auto it = map->find(id);
    if (it == map->end())
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Capability ID is missing"));
    return RemoteCapabilityRef{id, it->second.generation, direction};
}

std::expected<CapabilityId, Error> CapabilityRefs::resolve(RemoteCapabilityRef ref) const {
    if (closed_ || table_.closed())
        return std::unexpected(refs_error(ErrorCode::closed, "Capability references are closed"));
    const auto* map = entries(ref.direction);
    if (!map)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Invalid reference direction"));
    const auto it = map->find(ref.id);
    if (it == map->end() || it->second.generation != ref.generation)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Capability reference is missing or stale"));
    auto capability = table_.resolve(it->second.capability);
    if (!capability) return std::unexpected(capability.error());
    return it->second.capability;
}

std::expected<std::size_t, Error> CapabilityRefs::reference_count(RemoteCapabilityRef ref) const {
    auto capability = resolve(ref);
    if (!capability) return std::unexpected(capability.error());
    return entries(ref.direction)->find(ref.id)->second.references;
}

std::expected<void, Error> CapabilityRefs::retain(RemoteCapabilityRef ref, std::size_t count) {
    auto capability = resolve(ref);
    if (!capability) return std::unexpected(capability.error());
    if (count == 0)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Reference count must be positive"));
    auto& references = entries(ref.direction)->find(ref.id)->second.references;
    if (count > std::numeric_limits<std::size_t>::max() - references)
        return std::unexpected(refs_error(ErrorCode::limit, "Capability reference count overflow"));
    references += count;
    return {};
}

std::expected<void, Error> CapabilityRefs::release(RemoteCapabilityRef ref, std::size_t count) {
    auto capability = resolve(ref);
    if (!capability) return std::unexpected(capability.error());
    auto* map = entries(ref.direction);
    auto it = map->find(ref.id);
    if (count == 0 || count > it->second.references)
        return std::unexpected(refs_error(ErrorCode::invalid_capability, "Invalid capability release count"));
    if (count == it->second.references) {
        auto released = table_.release(*capability);
        if (!released) return std::unexpected(released.error());
        map->erase(it);
    } else {
        it->second.references -= count;
    }
    return {};
}

void CapabilityRefs::close() noexcept {
    if (closed_) return;
    closed_ = true;
    for (auto& [id, entry] : imports_) {
        (void)id;
        if (!table_.closed()) (void)table_.release(entry.capability);
    }
    for (auto& [id, entry] : exports_) {
        (void)id;
        if (!table_.closed()) (void)table_.release(entry.capability);
    }
    imports_.clear();
    exports_.clear();
}

} // namespace cx::model::capnp::rpc
