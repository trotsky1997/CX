// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/core/buffer.hpp>
#include <cx/ipc/endpoint.hpp>
#include <cx/net/endpoint.hpp>

#include <array>
#include <cstddef>
#include <optional>

namespace cx::api {

inline constexpr std::size_t worker_endpoint_wire_size = 24;

struct WorkerBoundEndpoint { std::size_t index; net::Endpoint endpoint; };

[[nodiscard]] inline bool is_local_worker_address(const net::Endpoint& endpoint) noexcept {
    if (endpoint.scope_id() != 0) return false;
    const auto address = endpoint.address_bytes();
    if (endpoint.family() == net::AddressFamily::ipv4) return address[0] == std::byte{127};
    for (std::size_t i = 0; i < 15; ++i) if (address[i] != std::byte{}) return false;
    return address[15] == std::byte{1};
}
[[nodiscard]] inline bool is_bound_worker_endpoint(const net::Endpoint& endpoint) noexcept {
    return endpoint.port() != 0 && is_local_worker_address(endpoint);
}

// Fixed-width transport for a worker's already-bound local service endpoint.
// It does not discover or create network endpoints.
[[nodiscard]] ipc::Result<std::array<std::byte, worker_endpoint_wire_size>>
encode_worker_endpoint(const net::Endpoint& endpoint);

// An all-zero wire value represents a worker that has not bound an endpoint yet.
[[nodiscard]] ipc::Result<std::optional<net::Endpoint>>
decode_worker_endpoint(cx::Bytes wire);

} // namespace cx::api
