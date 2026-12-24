// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_service_binding.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <stop_token>
#include <utility>

namespace cx::model::capnp::rpc {

// Routes exact interface and method identities to local capabilities. Routes
// may be added during configuration; the first call seals the router.
class ServiceRouter final : public Capability {
public:
    using MethodKey = std::pair<std::uint64_t, std::uint16_t>;

private:
    std::map<MethodKey, std::shared_ptr<Capability>> routes_;
    std::size_t capacity_;
    bool sealed_ = false;

    static Error error(ErrorCode code, const char* message) {
        return Error{code, message};
    }

public:
    explicit ServiceRouter(std::size_t capacity) : capacity_(capacity) {}

    ServiceRouter(const ServiceRouter&) = delete;
    ServiceRouter& operator=(const ServiceRouter&) = delete;

    [[nodiscard]] std::expected<void, Error> add(
        std::uint64_t interface_id, std::uint16_t method_id,
        std::shared_ptr<Capability> capability) {
        if (sealed_)
            return std::unexpected(error(ErrorCode::closed, "Service router is sealed"));
        if (!capability)
            return std::unexpected(error(ErrorCode::invalid_capability, "Service route capability is null"));

        const MethodKey key{interface_id, method_id};
        if (routes_.contains(key))
            return std::unexpected(error(ErrorCode::invalid_capability, "Service route already exists"));
        if (routes_.size() >= capacity_)
            return std::unexpected(error(ErrorCode::limit, "Service router route limit reached"));
        routes_.emplace(key, std::move(capability));
        return {};
    }

    template<std::uint64_t InterfaceId, std::uint16_t MethodId,
             binding_impl::BoundModel Request, binding_impl::BoundModel Response,
             class Function>
    [[nodiscard]] std::expected<void, Error> add(
        Function&& function,
        binding_impl::CodecOptions request_options = {},
        binding_impl::CodecOptions response_options = {}) {
        return add(InterfaceId, MethodId,
            make_service_method<InterfaceId, MethodId, Request, Response>(
                std::forward<Function>(function), request_options, response_options));
    }

    [[nodiscard]] std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override {
        sealed_ = true;
        if (stop.stop_requested())
            return std::unexpected(error(ErrorCode::cancelled, "Call cancelled before routing"));

        const auto found = routes_.find(MethodKey{interface_id, method_id});
        if (found == routes_.end())
            return std::unexpected(error(ErrorCode::unsupported_method, "Unsupported local service method"));
        return found->second->call(interface_id, method_id, parameters, stop);
    }

    [[nodiscard]] std::size_t size() const noexcept { return routes_.size(); }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool sealed() const noexcept { return sealed_; }
};

} // namespace cx::model::capnp::rpc
