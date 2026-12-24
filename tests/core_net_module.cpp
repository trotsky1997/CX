// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

import cx.core;
import cx.net;

int main() {
    using namespace std::chrono_literals;
    using cx::net::AddressFamily;
    using cx::net::Endpoint;
    using cx::net::EndpointErrorCode;

    // Parse, inspect, and format a value without opening a socket.
    auto parsed = Endpoint::parse(cx::TextView{"127.0.0.1:8080"});
    assert(parsed.has_value());
    const Endpoint endpoint = parsed.value();
    assert(endpoint.family() == AddressFamily::ipv4);
    assert(endpoint.port() == 8080);
    assert(endpoint.scope_id() == 0);

    std::array<char, 32> formatted{};
    const auto format_result = endpoint.format_into(formatted);
    assert(format_result.written == format_result.required);
    assert(std::string_view(formatted.data(), format_result.written) == "127.0.0.1:8080");

    // A short destination reports the required size and writes only what fits.
    std::array<char, 4> short_buffer{};
    const auto short_result = endpoint.format_into(short_buffer);
    assert(short_result.required == format_result.required);
    assert(short_result.written <= short_buffer.size());

    auto invalid = Endpoint::parse(cx::TextView{"127.0.0.1:not-a-port"});
    assert(!invalid.has_value());
    assert(invalid.error().code == EndpointErrorCode::invalid_port);

    const std::array<std::byte, 4> loopback_bytes{
        std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}};
    const auto constructed = Endpoint::from_ipv4(loopback_bytes, 8080);
    assert(constructed == endpoint);
    assert(constructed.address_bytes()[0] == std::byte{127});

    // Operations on default, closed handles must return their declared NetError type.
    cx::net::TcpStream stream;
    std::array<std::byte, 8> read_buffer{};
    auto read_result = stream.read_some(cx::MutableBytes{read_buffer});
    assert(!read_result.has_value());
    assert(!read_result.error().operation.empty());

    const std::array<std::byte, 2> write_buffer{std::byte{1}, std::byte{2}};
    auto write_result = stream.write_some(cx::Bytes{write_buffer});
    assert(!write_result.has_value());
    assert(!write_result.error().operation.empty());

    auto read_timeout_result = stream.set_read_timeout(10ms);
    assert(!read_timeout_result.has_value());
    assert(!read_timeout_result.error().operation.empty());
    auto write_timeout_result = stream.set_write_timeout(10ms);
    assert(!write_timeout_result.has_value());
    assert(!write_timeout_result.error().operation.empty());
    auto nodelay_result = stream.set_nodelay(true);
    assert(!nodelay_result.has_value());
    assert(!nodelay_result.error().operation.empty());
    auto shutdown_result = stream.shutdown_write();
    assert(!shutdown_result.has_value());
    assert(!shutdown_result.error().operation.empty());

    cx::net::Listener listener;
    auto accept_result = listener.accept();
    assert(!accept_result.has_value());
    assert(!accept_result.error().operation.empty());
    auto listener_endpoint_result = listener.local_endpoint();
    assert(!listener_endpoint_result.has_value());
    assert(!listener_endpoint_result.error().operation.empty());

    cx::net::DatagramSocket datagram;
    auto send_result = datagram.send_to(cx::Bytes{write_buffer}, endpoint);
    assert(!send_result.has_value());
    assert(!send_result.error().operation.empty());
    auto receive_result = datagram.recv_from(cx::MutableBytes{read_buffer});
    assert(!receive_result.has_value());
    assert(!receive_result.error().operation.empty());
    auto datagram_read_timeout_result = datagram.set_read_timeout(10ms);
    assert(!datagram_read_timeout_result.has_value());
    assert(!datagram_read_timeout_result.error().operation.empty());
    auto datagram_write_timeout_result = datagram.set_write_timeout(10ms);
    assert(!datagram_write_timeout_result.has_value());
    assert(!datagram_write_timeout_result.error().operation.empty());
    auto datagram_endpoint_result = datagram.local_endpoint();
    assert(!datagram_endpoint_result.has_value());
    assert(!datagram_endpoint_result.error().operation.empty());
}
