#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#endif

namespace cx::net {

enum class AddressFamily : std::uint8_t { ipv4, ipv6 };

enum class EndpointErrorCode : std::uint8_t {
    invalid_syntax,
    invalid_address,
    invalid_port,
    invalid_scope
};

struct EndpointError {
    EndpointErrorCode code = EndpointErrorCode::invalid_syntax;
    std::size_t offset = 0;
};

struct FormatResult {
    std::size_t written = 0;
    std::size_t required = 0;
};

class Endpoint {
public:
    static Endpoint from_ipv4(std::array<std::byte, 4> address, std::uint16_t port) noexcept {
        Endpoint result;
        result.family_ = AddressFamily::ipv4;
        for (std::size_t i = 0; i < address.size(); ++i) result.address_[i] = address[i];
        result.port_ = port;
        return result;
    }

    static Endpoint from_ipv6(std::array<std::byte, 16> address, std::uint16_t port,
                              std::uint32_t scope_id = 0) noexcept {
        Endpoint result;
        result.family_ = AddressFamily::ipv6;
        result.address_ = address;
        result.port_ = port;
        result.scope_id_ = scope_id;
        return result;
    }

    AddressFamily family() const noexcept { return family_; }
    std::array<std::byte, 16> address_bytes() const noexcept { return address_; }
    std::uint16_t port() const noexcept { return port_; }
    std::uint32_t scope_id() const noexcept { return scope_id_; }

    static cx::Result<Endpoint, EndpointError> parse(cx::TextView text);
    FormatResult format_into(std::span<char> output) const noexcept;

    friend bool operator==(const Endpoint&, const Endpoint&) = default;

private:
    AddressFamily family_ = AddressFamily::ipv4;
    std::array<std::byte, 16> address_{};
    std::uint16_t port_ = 0;
    std::uint32_t scope_id_ = 0;
};

} // namespace cx::net
