// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_capabilities.hpp>
#include <cx/model/capnp_dispatch.hpp>
#include <cx/model/capnp_model.hpp>

#include <cstdint>
#include <exception>
#include <expected>
#include <functional>
#include <memory>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace cx::model::capnp::rpc {

namespace service_binding_detail {
template<class T>
std::expected<T, Error> decode(
    ::cx::Bytes bytes, ::cx::model::capnp::binding_impl::CodecOptions options) {
    auto value = ::cx::model::capnp::binding_impl::decode_model<T>(bytes, options);
    if (!value)
        return std::unexpected(Error{ErrorCode::failed, "Cap'n Proto request decode failed"});
    return std::move(*value);
}

template<class T>
std::expected<::cx::Buffer, Error> encode(
    const T& value, ::cx::model::capnp::binding_impl::CodecOptions options) {
    auto bytes = ::cx::model::capnp::binding_impl::encode_model(value, options);
    if (!bytes)
        return std::unexpected(Error{ErrorCode::failed, "Cap'n Proto response encode failed"});
    return std::move(*bytes);
}
} // namespace service_binding_detail

// The callable returns expected<Response, rpc::Error> and receives the
// decoded request and cancellation token.
template<std::uint64_t InterfaceId, std::uint16_t MethodId,
         ::cx::model::capnp::binding_impl::BoundModel Request,
         ::cx::model::capnp::binding_impl::BoundModel Response, class Function>
class ServiceMethod final : public Capability {
    Function function_;
    ::cx::model::capnp::binding_impl::CodecOptions request_options_;
    ::cx::model::capnp::binding_impl::CodecOptions response_options_;

public:
    ServiceMethod(Function function,
                  ::cx::model::capnp::binding_impl::CodecOptions request_options = {},
                  ::cx::model::capnp::binding_impl::CodecOptions response_options = {})
        : function_(std::move(function)), request_options_(request_options),
          response_options_(response_options) {}

    std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override {
        if (interface_id != InterfaceId || method_id != MethodId)
            return std::unexpected(Error{ErrorCode::unsupported_method, "Unsupported local service method"});
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::cancelled, "Call cancelled before decoding"});

        auto request = service_binding_detail::decode<Request>(parameters, request_options_);
        if (!request) return std::unexpected(request.error());

        std::expected<Response, Error> response;
        try {
            response = std::invoke(function_, std::move(*request), stop);
        } catch (const std::exception& e) {
            return std::unexpected(Error{ErrorCode::failed, e.what()});
        } catch (...) {
            return std::unexpected(Error{ErrorCode::failed, "Service threw a non-standard exception"});
        }
        if (!response) return std::unexpected(response.error());
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::cancelled, "Call cancelled before encoding"});
        return service_binding_detail::encode(*response, response_options_);
    }
};

template<std::uint64_t InterfaceId, std::uint16_t MethodId,
         ::cx::model::capnp::binding_impl::BoundModel Request,
         ::cx::model::capnp::binding_impl::BoundModel Response, class Function>
auto make_service_method(
    Function&& function,
    ::cx::model::capnp::binding_impl::CodecOptions request_options = {},
    ::cx::model::capnp::binding_impl::CodecOptions response_options = {}) {
    using F = std::decay_t<Function>;
    return std::make_shared<ServiceMethod<InterfaceId, MethodId, Request, Response, F>>(
        std::forward<Function>(function), request_options, response_options);
}

// Owning RAII reference to a table entry. Copies retain; destruction releases.
// CapabilityTable and LocalDispatcher must outlive every reference.
class CapabilityRef {
    CapabilityTable* table_ = nullptr;
    CapabilityId id_{};

    void reset() noexcept {
        if (table_) (void)table_->release(id_);
        table_ = nullptr;
    }

public:
    CapabilityRef() = default;
    CapabilityRef(CapabilityTable& table, CapabilityId id) : table_(&table), id_(id) {}
    CapabilityRef(const CapabilityRef& other) : table_(other.table_), id_(other.id_) {
        if (table_ && !table_->retain(id_)) table_ = nullptr;
    }
    CapabilityRef& operator=(const CapabilityRef& other) {
        if (this != &other) {
            CapabilityRef copy(other);
            swap(copy);
        }
        return *this;
    }
    CapabilityRef(CapabilityRef&& other) noexcept
        : table_(std::exchange(other.table_, nullptr)), id_(other.id_) {}
    CapabilityRef& operator=(CapabilityRef&& other) noexcept {
        if (this != &other) {
            reset();
            table_ = std::exchange(other.table_, nullptr);
            id_ = other.id_;
        }
        return *this;
    }
    ~CapabilityRef() { reset(); }

    void swap(CapabilityRef& other) noexcept {
        std::swap(table_, other.table_);
        std::swap(id_, other.id_);
    }
    explicit operator bool() const noexcept { return table_ != nullptr; }
    CapabilityId id() const noexcept { return id_; }

    std::expected<::cx::Buffer, Error> call(
        const LocalDispatcher& dispatcher, std::uint64_t interface_id,
        std::uint16_t method_id, ::cx::Bytes parameters,
        std::stop_token stop = {}) const {
        if (!table_)
            return std::unexpected(Error{ErrorCode::invalid_capability, "Capability reference is empty"});
        return dispatcher.dispatch(id_, interface_id, method_id, parameters, stop);
    }
};

inline std::expected<CapabilityRef, Error> register_service(
    CapabilityTable& table, std::shared_ptr<Capability> service) {
    auto id = table.insert(std::move(service));
    if (!id) return std::unexpected(id.error());
    return CapabilityRef{table, *id};
}

} // namespace cx::model::capnp::rpc
