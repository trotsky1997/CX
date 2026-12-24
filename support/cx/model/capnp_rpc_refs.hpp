// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_capabilities.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <unordered_map>

namespace cx::model::capnp::rpc {

using RemoteCapabilityId = std::uint32_t;

enum class ReferenceDirection { import_, export_ };

// A connection-local handle. Generations distinguish successive bindings of
// the same integer ID. The direction is part of the handle's identity.
struct RemoteCapabilityRef {
    RemoteCapabilityId id = 0;
    std::uint64_t generation = 0;
    ReferenceDirection direction = ReferenceDirection::import_;
    constexpr bool operator==(const RemoteCapabilityRef&) const = default;
};

// Caller-owned, single-threaded reference bookkeeping for one local connection.
// The table must outlive this object. Each binding owns one table reference;
// its logical reference count determines when that table reference is released.
// IDs and generations are local bookkeeping and do not define a wire format.
class CapabilityRefs {
    struct Entry {
        CapabilityId capability;
        std::uint64_t generation;
        std::size_t references;
    };
    using Entries = std::unordered_map<RemoteCapabilityId, Entry>;

    CapabilityTable& table_;
    Entries imports_;
    Entries exports_;
    std::size_t max_imports_;
    std::size_t max_exports_;
    std::uint64_t next_generation_ = 1;
    bool closed_ = false;

    Entries* entries(ReferenceDirection direction) noexcept;
    const Entries* entries(ReferenceDirection direction) const noexcept;
    std::expected<RemoteCapabilityRef, Error> bind(ReferenceDirection direction,
        RemoteCapabilityId id, CapabilityId capability, std::size_t count);

public:
    CapabilityRefs(CapabilityTable& table, std::size_t max_imports,
                   std::size_t max_exports);
    ~CapabilityRefs();
    CapabilityRefs(const CapabilityRefs&) = delete;
    CapabilityRefs& operator=(const CapabilityRefs&) = delete;
    CapabilityRefs(CapabilityRefs&&) = delete;
    CapabilityRefs& operator=(CapabilityRefs&&) = delete;

    // Both operations bind an existing local capability. The caller keeps
    // its original table reference. Duplicate IDs in a direction are errors.
    [[nodiscard]] std::expected<RemoteCapabilityRef, Error> import_capability(
        RemoteCapabilityId id, CapabilityId capability, std::size_t count = 1);
    [[nodiscard]] std::expected<RemoteCapabilityRef, Error> export_capability(
        RemoteCapabilityId id, CapabilityId capability, std::size_t count = 1);

    // Obtain the current handle for an integer ID without changing its count.
    [[nodiscard]] std::expected<RemoteCapabilityRef, Error> lookup(
        ReferenceDirection direction, RemoteCapabilityId id) const;
    [[nodiscard]] std::expected<CapabilityId, Error> resolve(RemoteCapabilityRef ref) const;
    [[nodiscard]] std::expected<std::size_t, Error> reference_count(RemoteCapabilityRef ref) const;
    [[nodiscard]] std::expected<void, Error> retain(RemoteCapabilityRef ref, std::size_t count = 1);
    [[nodiscard]] std::expected<void, Error> release(RemoteCapabilityRef ref, std::size_t count = 1);

    // Releases all owned table references. Safe after table.close() and on
    // repeated calls. The table itself remains owned by the caller.
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t import_count() const noexcept { return imports_.size(); }
    [[nodiscard]] std::size_t export_count() const noexcept { return exports_.size(); }
};

} // namespace cx::model::capnp::rpc
