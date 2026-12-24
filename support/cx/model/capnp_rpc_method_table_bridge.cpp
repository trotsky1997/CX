// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_method_table_bridge.hpp>

#include <exception>
#include <utility>

namespace cx::model::capnp::rpc {
namespace {

Error error(ErrorCode code, const char* message) {
    return Error{code, message};
}

} // namespace

MethodTableBridge::MethodTableBridge(interface_dispatch::Table table)
    : table_(std::move(table)) {}

std::expected<std::uint16_t, Error> MethodTableBridge::resolve(
    std::string_view declaring_interface, std::string_view method_name,
    bool streaming) const {
    if (streaming)
        return std::unexpected(error(ErrorCode::unsupported_method, "Streaming methods are unsupported"));
    const interface_dispatch::Entry* match = nullptr;
    for (const auto& entry : table_.entries()) {
        if (entry.declaring_interface != declaring_interface || entry.method.name != method_name)
            continue;
        if (match)
            return std::unexpected(error(ErrorCode::invalid_capability, "Ambiguous method name"));
        match = &entry;
    }
    if (!match)
        return std::unexpected(error(ErrorCode::unsupported_method, "Unknown declared method"));
    return match->method.ordinal;
}

std::expected<void, Error> MethodTableBridge::add(
    std::uint64_t interface_id, std::string_view declaring_interface,
    std::uint16_t method_id, Route route, bool streaming) {
    if (sealed_)
        return std::unexpected(error(ErrorCode::closed, "Method bridge is sealed"));
    if (!route.callback && !route.capability)
        return std::unexpected(error(ErrorCode::invalid_capability, "Method route is empty"));
    auto entry = table_.find(declaring_interface, method_id, streaming);
    if (!entry)
        return std::unexpected(error(ErrorCode::unsupported_method, "Unknown or unsupported declared method"));
    for (const auto& [id, name] : interfaces_) {
        if ((id == interface_id && name != declaring_interface) ||
            (id != interface_id && name == declaring_interface))
            return std::unexpected(error(ErrorCode::invalid_capability, "Interface identity conflicts with an existing binding"));
    }
    const MethodKey key{interface_id, method_id};
    if (routes_.contains(key))
        return std::unexpected(error(ErrorCode::invalid_capability, "Method route already exists"));

    // Roll back the identity insertion if route allocation fails.
    auto [identity, inserted] = interfaces_.try_emplace(interface_id, declaring_interface);
    try {
        routes_.emplace(key, std::move(route));
    } catch (...) {
        if (inserted) interfaces_.erase(identity);
        throw;
    }
    return {};
}

std::expected<void, Error> MethodTableBridge::bind(
    std::uint64_t interface_id, std::string_view declaring_interface,
    std::uint16_t method_id, Callback callback, bool streaming) {
    return add(interface_id, declaring_interface, method_id,
               Route{std::move(callback), {}}, streaming);
}

std::expected<void, Error> MethodTableBridge::bind(
    std::uint64_t interface_id, std::string_view declaring_interface,
    std::uint16_t method_id, std::shared_ptr<Capability> capability, bool streaming) {
    return add(interface_id, declaring_interface, method_id,
               Route{{}, std::move(capability)}, streaming);
}

std::expected<void, Error> MethodTableBridge::bind(
    std::uint64_t interface_id, std::string_view declaring_interface,
    std::string_view method_name, Callback callback, bool streaming) {
    if (sealed_)
        return std::unexpected(error(ErrorCode::closed, "Method bridge is sealed"));
    auto ordinal = resolve(declaring_interface, method_name, streaming);
    if (!ordinal) return std::unexpected(ordinal.error());
    return bind(interface_id, declaring_interface, *ordinal, std::move(callback), streaming);
}

std::expected<void, Error> MethodTableBridge::bind(
    std::uint64_t interface_id, std::string_view declaring_interface,
    std::string_view method_name, std::shared_ptr<Capability> capability, bool streaming) {
    if (sealed_)
        return std::unexpected(error(ErrorCode::closed, "Method bridge is sealed"));
    auto ordinal = resolve(declaring_interface, method_name, streaming);
    if (!ordinal) return std::unexpected(ordinal.error());
    return bind(interface_id, declaring_interface, *ordinal, std::move(capability), streaming);
}

std::expected<::cx::Buffer, Error> MethodTableBridge::call(
    std::uint64_t interface_id, std::uint16_t method_id,
    ::cx::Bytes parameters, std::stop_token stop) {
    sealed_ = true;
    if (stop.stop_requested())
        return std::unexpected(error(ErrorCode::cancelled, "Call cancelled before execution"));
    auto found = routes_.find(MethodKey{interface_id, method_id});
    if (found == routes_.end())
        return std::unexpected(error(ErrorCode::unsupported_method, "No local route for method identity"));
    try {
        const auto& route = found->second;
        auto result = route.capability
            ? route.capability->call(interface_id, method_id, parameters, stop)
            : route.callback(interface_id, method_id, parameters, stop);
        if (stop.stop_requested())
            return std::unexpected(error(ErrorCode::cancelled, "Call cancelled before response publication"));
        return result;
    } catch (const std::exception& e) {
        return std::unexpected(Error{ErrorCode::failed, e.what()});
    } catch (...) {
        return std::unexpected(error(ErrorCode::failed, "Local method threw a non-standard exception"));
    }
}

} // namespace cx::model::capnp::rpc
