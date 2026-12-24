// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/capnp_service.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <stop_token>
#include <variant>
#include <vector>

namespace cx::ipc {

struct CapnpMethodId {
    std::uint64_t interface_id;
    std::uint16_t method_id;
    constexpr bool operator==(const CapnpMethodId&) const = default;
};

enum class RegistryFault { duplicate, missing, limit, missing_owner };

struct RegistryDiagnostic {
    RegistryFault fault;
    CapnpMethodId method;
};

using RegistryError = std::variant<RegistryDiagnostic, ServiceError>;
template<class T> using RegistryResult = std::expected<T, RegistryError>;

// Application-level routing for CXIP v1. Method identity is supplied by the
// application because the CXIP correlation ID does not encode a method.
// The dispatcher and its capability table must outlive the registry.
// Confine registry access and mutation to one thread.
class CapnpServiceRegistry {
    struct Entry {
        CapnpMethodId method;
        capnp_rpc::CapabilityId capability;
        std::shared_ptr<const void> owner;
    };

    const capnp_rpc::LocalDispatcher& dispatcher_;
    std::size_t max_methods_;
    std::vector<Entry> entries_;

public:
    explicit CapnpServiceRegistry(const capnp_rpc::LocalDispatcher&, std::size_t max_methods = 128);
    CapnpServiceRegistry(const CapnpServiceRegistry&) = delete;
    CapnpServiceRegistry& operator=(const CapnpServiceRegistry&) = delete;

    // owner retains the application capability handle corresponding to binding.
    // Multiple methods may share the same owner.
    RegistryResult<void> add(CapnpServiceBinding binding, std::shared_ptr<const void> owner);
    RegistryResult<void> remove(CapnpMethodId method);
    void clear() noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

    // The caller obtains method identity from its application protocol.
    RegistryResult<Frame> dispatch(const Frame& request, CapnpMethodId method,
                                   FrameLimits limits = {}, std::stop_token stop = {}) const;
};

} // namespace cx::ipc
