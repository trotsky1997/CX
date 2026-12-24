// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service_registry.hpp>

#include <algorithm>
#include <utility>

namespace cx::ipc {
namespace {
auto registry_error(RegistryFault fault, CapnpMethodId method) {
    return std::unexpected(RegistryError{RegistryDiagnostic{fault, method}});
}
} // namespace

CapnpServiceRegistry::CapnpServiceRegistry(const capnp_rpc::LocalDispatcher& dispatcher,
                                           std::size_t max_methods)
    : dispatcher_(dispatcher), max_methods_(max_methods) {}

RegistryResult<void> CapnpServiceRegistry::add(CapnpServiceBinding binding,
                                              std::shared_ptr<const void> owner) {
    const CapnpMethodId method{binding.interface_id, binding.method_id};
    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [method](const Entry& entry) { return entry.method == method; });
    if (found != entries_.end()) return registry_error(RegistryFault::duplicate, method);
    if (!owner) return registry_error(RegistryFault::missing_owner, method);
    if (entries_.size() >= max_methods_) return registry_error(RegistryFault::limit, method);
    entries_.push_back(Entry{method, binding.capability, std::move(owner)});
    return {};
}

RegistryResult<void> CapnpServiceRegistry::remove(CapnpMethodId method) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [method](const Entry& entry) { return entry.method == method; });
    if (found == entries_.end()) return registry_error(RegistryFault::missing, method);
    entries_.erase(found);
    return {};
}

void CapnpServiceRegistry::clear() noexcept {
    entries_.clear();
}

RegistryResult<Frame> CapnpServiceRegistry::dispatch(const Frame& request, CapnpMethodId method,
                                                    FrameLimits limits, std::stop_token stop) const {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [method](const Entry& entry) { return entry.method == method; });
    if (found == entries_.end()) return registry_error(RegistryFault::missing, method);
    const CapnpServiceBinding binding{found->capability, method.interface_id, method.method_id};
    const auto owner = found->owner;
    auto result = dispatch_capnp_frame(request, dispatcher_, binding, limits, stop);
    if (!result) return std::unexpected(RegistryError{result.error()});
    return std::move(*result);
}

} // namespace cx::ipc
