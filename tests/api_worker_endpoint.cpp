// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_endpoint.hpp>

#include <array>
#include <cassert>
#include <cstddef>

namespace {

void ipv4_round_trip() {
    const auto endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 43120);
    const auto encoded = cx::api::encode_worker_endpoint(endpoint);
    assert(encoded.has_value());
    const auto decoded = cx::api::decode_worker_endpoint(encoded.value());
    assert(decoded.has_value());
    assert(decoded.value().has_value());
    assert(*decoded.value() == endpoint);
}

void scoped_ipv6_round_trip() {
    const auto endpoint = cx::net::Endpoint::from_ipv6(
        {std::byte{0xfe}, std::byte{0x80}, std::byte{}, std::byte{},
         std::byte{}, std::byte{}, std::byte{}, std::byte{},
         std::byte{}, std::byte{}, std::byte{}, std::byte{},
         std::byte{}, std::byte{}, std::byte{}, std::byte{1}}, 8080, 0x01020304);
    const auto encoded = cx::api::encode_worker_endpoint(endpoint);
    assert(encoded.has_value());
    const auto decoded = cx::api::decode_worker_endpoint(encoded.value());
    assert(decoded.has_value());
    assert(decoded.value().has_value());
    assert(*decoded.value() == endpoint);
}

void empty_value() {
    const std::array<std::byte, cx::api::worker_endpoint_wire_size> wire{};
    const auto decoded = cx::api::decode_worker_endpoint(wire);
    assert(decoded.has_value());
    assert(!decoded.value().has_value());
}

void rejects_malformed_values() {
    const std::array<std::byte, cx::api::worker_endpoint_wire_size - 1> short_wire{};
    assert(!cx::api::decode_worker_endpoint(short_wire).has_value());

    std::array<std::byte, cx::api::worker_endpoint_wire_size> zero_port{};
    zero_port[0] = std::byte{1};
    zero_port[1] = std::byte{4};
    assert(!cx::api::decode_worker_endpoint(zero_port).has_value());

    const auto endpoint = cx::net::Endpoint::from_ipv4(
        {std::byte{10}, std::byte{0}, std::byte{0}, std::byte{1}}, 0);
    assert(!cx::api::encode_worker_endpoint(endpoint).has_value());
}

} // namespace

int main() {
    ipv4_round_trip();
    scoped_ipv6_round_trip();
    empty_value();
    rejects_malformed_values();
}
