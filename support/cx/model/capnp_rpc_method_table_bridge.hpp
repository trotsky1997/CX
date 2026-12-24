// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_interface_dispatch_table.hpp>
#include <cx/model/capnp_capabilities.hpp>

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

namespace cx::model::capnp::rpc {

// Local dispatch for generated interfaces. The caller supplies the generated
// interface ID corresponding to each declaring interface in the parsed table.
// Configuration and calls must be serialized by the caller.
class MethodTableBridge final : public Capability {
public:
    using MethodKey = std::pair<std::uint64_t, std::uint16_t>;
    using Callback = std::function<std::expected<::cx::Buffer, Error>(
        std::uint64_t, std::uint16_t, ::cx::Bytes, std::stop_token)>;

    explicit MethodTableBridge(interface_dispatch::Table table);
    MethodTableBridge(const MethodTableBridge&) = delete;
    MethodTableBridge& operator=(const MethodTableBridge&) = delete;

    // Resolve a method within its declaring interface. Inherited methods use
    // the ID and name of their declaring interface.
    [[nodiscard]] std::expected<std::uint16_t, Error> resolve(
        std::string_view declaring_interface, std::string_view method_name,
        bool streaming = false) const;

    [[nodiscard]] std::expected<void, Error> bind(
        std::uint64_t interface_id, std::string_view declaring_interface,
        std::uint16_t method_id, Callback callback, bool streaming = false);
    [[nodiscard]] std::expected<void, Error> bind(
        std::uint64_t interface_id, std::string_view declaring_interface,
        std::uint16_t method_id, std::shared_ptr<Capability> capability,
        bool streaming = false);
    [[nodiscard]] std::expected<void, Error> bind(
        std::uint64_t interface_id, std::string_view declaring_interface,
        std::string_view method_name, Callback callback, bool streaming = false);
    [[nodiscard]] std::expected<void, Error> bind(
        std::uint64_t interface_id, std::string_view declaring_interface,
        std::string_view method_name, std::shared_ptr<Capability> capability,
        bool streaming = false);

    [[nodiscard]] std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override;

    [[nodiscard]] std::size_t size() const noexcept { return routes_.size(); }
    [[nodiscard]] bool sealed() const noexcept { return sealed_; }

private:
    struct Route {
        Callback callback;
        std::shared_ptr<Capability> capability;
    };

    interface_dispatch::Table table_;
    std::map<MethodKey, Route> routes_;
    std::map<std::uint64_t, std::string> interfaces_;
    bool sealed_ = false;

    [[nodiscard]] std::expected<void, Error> add(
        std::uint64_t interface_id, std::string_view declaring_interface,
        std::uint16_t method_id, Route route, bool streaming);
};

} // namespace cx::model::capnp::rpc
