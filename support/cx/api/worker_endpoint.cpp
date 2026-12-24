// SPDX-License-Identifier: Apache-2.0
#include "worker_endpoint.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>

namespace cx::api {
namespace {

constexpr std::byte wire_version{1};
constexpr std::byte family_ipv4{4};
constexpr std::byte family_ipv6{6};

std::unexpected<ipc::Error> invalid_wire(std::string message) {
    return std::unexpected(ipc::Error{ipc::ErrorCode::invalid_frame, "worker_endpoint", std::move(message), 0});
}

void put_u16_be(std::array<std::byte, worker_endpoint_wire_size>& out,
                std::size_t offset, std::uint16_t value) noexcept {
    out[offset] = static_cast<std::byte>((value >> 8) & 0xff);
    out[offset + 1] = static_cast<std::byte>(value & 0xff);
}

void put_u32_be(std::array<std::byte, worker_endpoint_wire_size>& out,
                std::size_t offset, std::uint32_t value) noexcept {
    out[offset] = static_cast<std::byte>((value >> 24) & 0xff);
    out[offset + 1] = static_cast<std::byte>((value >> 16) & 0xff);
    out[offset + 2] = static_cast<std::byte>((value >> 8) & 0xff);
    out[offset + 3] = static_cast<std::byte>(value & 0xff);
}

std::uint16_t get_u16_be(cx::Bytes in, std::size_t offset) noexcept {
    return static_cast<std::uint16_t>((std::to_integer<std::uint16_t>(in[offset]) << 8) |
                                      std::to_integer<std::uint16_t>(in[offset + 1]));
}

std::uint32_t get_u32_be(cx::Bytes in, std::size_t offset) noexcept {
    return (std::to_integer<std::uint32_t>(in[offset]) << 24) |
           (std::to_integer<std::uint32_t>(in[offset + 1]) << 16) |
           (std::to_integer<std::uint32_t>(in[offset + 2]) << 8) |
           std::to_integer<std::uint32_t>(in[offset + 3]);
}

} // namespace

ipc::Result<std::array<std::byte, worker_endpoint_wire_size>>
encode_worker_endpoint(const net::Endpoint& endpoint) {
    if (endpoint.port() == 0)
        return invalid_wire("bound endpoint port must be nonzero");

    std::array<std::byte, worker_endpoint_wire_size> wire{};
    wire[0] = wire_version;
    put_u16_be(wire, 2, endpoint.port());
    const auto address = endpoint.address_bytes();

    switch (endpoint.family()) {
    case net::AddressFamily::ipv4:
        if (endpoint.scope_id() != 0)
            return invalid_wire("IPv4 endpoint scope must be zero");
        wire[1] = family_ipv4;
        std::copy_n(address.begin(), 4, wire.begin() + 8);
        break;
    case net::AddressFamily::ipv6:
        wire[1] = family_ipv6;
        put_u32_be(wire, 4, endpoint.scope_id());
        std::copy(address.begin(), address.end(), wire.begin() + 8);
        break;
    default:
        return invalid_wire("unknown endpoint address family");
    }
    return wire;
}

ipc::Result<std::optional<net::Endpoint>> decode_worker_endpoint(cx::Bytes wire) {
    if (wire.size() != worker_endpoint_wire_size)
        return invalid_wire("worker endpoint wire value must be exactly 24 bytes");

    const bool all_zero = std::all_of(wire.begin(), wire.end(),
                                      [](std::byte value) { return value == std::byte{}; });
    if (all_zero)
        return std::optional<net::Endpoint>{};

    if (wire[0] != wire_version)
        return invalid_wire("unsupported worker endpoint wire version");
    const auto port = get_u16_be(wire, 2);
    if (port == 0)
        return invalid_wire("bound endpoint port must be nonzero");

    if (wire[1] == family_ipv4) {
        if (get_u32_be(wire, 4) != 0)
            return invalid_wire("IPv4 endpoint scope must be zero");
        for (std::size_t i = 12; i < worker_endpoint_wire_size; ++i) {
            if (wire[i] != std::byte{})
                return invalid_wire("IPv4 endpoint trailing address bytes must be zero");
        }
        std::array<std::byte, 4> address{};
        std::copy_n(wire.begin() + 8, address.size(), address.begin());
        return std::optional<net::Endpoint>{net::Endpoint::from_ipv4(address, port)};
    }

    if (wire[1] == family_ipv6) {
        std::array<std::byte, 16> address{};
        std::copy_n(wire.begin() + 8, address.size(), address.begin());
        return std::optional<net::Endpoint>{
            net::Endpoint::from_ipv6(address, port, get_u32_be(wire, 4))};
    }

    return invalid_wire("unknown worker endpoint address family");
}

} // namespace cx::api
