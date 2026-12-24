// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_rpc_refs.hpp>
#include <cx/model/capnp_rpc_wire_contract.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace cx::model::capnp::rpc::standard {

// Owning helper that exports caller-owned local CapabilityId values as
// two-party sender-hosted CapabilityDescriptor entries in standard RPC Payload
// values using CapabilityTable/CapabilityRefs generation ownership.
class PayloadExporter {
public:
    struct Limits {
        RemoteCapabilityId first_wire_id = 1;
    };

    struct ExplicitBinding {
        RemoteCapabilityId wire_id = 0;
        CapabilityId capability{};
    };

    explicit PayloadExporter(CapabilityRefs& references);
    PayloadExporter(CapabilityRefs& references, Limits limits);
    ~PayloadExporter();

    PayloadExporter(const PayloadExporter&) = delete;
    PayloadExporter& operator=(const PayloadExporter&) = delete;
    PayloadExporter(PayloadExporter&&) = delete;
    PayloadExporter& operator=(PayloadExporter&&) = delete;

    [[nodiscard]] std::expected<Payload, Error> export_payload(
        std::uint32_t question,
        ::cx::Buffer content,
        std::span<const CapabilityId> capabilities);

    [[nodiscard]] std::expected<Payload, Error> export_payload_with_ids(
        std::uint32_t question,
        ::cx::Buffer content,
        std::span<const ExplicitBinding> capabilities);

    [[nodiscard]] std::expected<Payload, Error> export_capability_payload(
        std::uint32_t question,
        CapabilityId capability);

    [[nodiscard]] std::expected<Payload, Error> export_capability_payload_with_id(
        std::uint32_t question,
        ExplicitBinding binding);

    [[nodiscard]] std::expected<void, Error> finish(const Finish& message);

    void close() noexcept;

    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t pending_question_count() const noexcept {
        return pending_questions_.size();
    }
    [[nodiscard]] std::size_t tracked_export_count() const noexcept {
        return exports_by_capability_.size();
    }
    [[nodiscard]] std::expected<RemoteCapabilityRef, Error> lookup_export(
        CapabilityId capability) const;

private:
    struct CapabilityIdLess {
        constexpr bool operator()(CapabilityId a, CapabilityId b) const noexcept {
            if (a.slot != b.slot) return a.slot < b.slot;
            return a.generation < b.generation;
        }
    };

    struct RequestEntry {
        CapabilityId capability{};
        std::optional<RemoteCapabilityId> explicit_wire_id;
    };

    struct AcquiredRef {
        RemoteCapabilityRef ref;
        CapabilityId capability{};
        bool created_mapping = false;
    };

    struct PendingRef {
        RemoteCapabilityRef ref;
        CapabilityId capability{};
        std::size_t count = 0;
    };

    CapabilityRefs& references_;
    Limits limits_{};
    RemoteCapabilityId next_wire_id_ = 1;
    bool closed_ = false;
    std::map<CapabilityId, RemoteCapabilityRef, CapabilityIdLess> exports_by_capability_;
    std::map<std::uint32_t, std::vector<PendingRef>> pending_questions_;

    [[nodiscard]] std::expected<Payload, Error> export_entries(
        std::uint32_t question,
        ::cx::Buffer content,
        bool content_is_capability,
        std::span<const RequestEntry> entries);
    [[nodiscard]] std::expected<AcquiredRef, Error> acquire_export(
        CapabilityId capability,
        std::optional<RemoteCapabilityId> explicit_wire_id);
    [[nodiscard]] std::expected<RemoteCapabilityId, Error> allocate_wire_id();
    void rollback_acquired(
        const std::vector<AcquiredRef>& acquired,
        RemoteCapabilityId saved_next_wire_id) noexcept;
};

} // namespace cx::model::capnp::rpc::standard
