// SPDX-License-Identifier: Apache-2.0
#include "cx/net.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using cx::net::AddressFamily;
using cx::net::Endpoint;

std::byte byte(unsigned value) { return static_cast<std::byte>(value); }

Endpoint loopback4(std::uint16_t port) {
    return Endpoint::from_ipv4({byte(127), byte(0), byte(0), byte(1)}, port);
}

void endpoint_values_and_formatting() {
    const auto v4 = Endpoint::from_ipv4({byte(192), byte(0), byte(2), byte(9)}, 65535);
    assert(v4.family() == AddressFamily::ipv4);
    assert(v4.port() == 65535);
    const auto bytes4 = v4.address_bytes();
    assert(bytes4[0] == byte(192) && bytes4[1] == byte(0));
    assert(bytes4[2] == byte(2) && bytes4[3] == byte(9));
    assert(v4.scope_id() == 0);

    const auto v6 = Endpoint::from_ipv6(
        {byte(0x20), byte(0x01), byte(0x0d), byte(0xb8), byte(0), byte(0), byte(0), byte(0),
         byte(0), byte(0), byte(0), byte(0), byte(0), byte(0), byte(0), byte(1)}, 0, 7);
    assert(v6.family() == AddressFamily::ipv6);
    assert(v6.port() == 0);
    assert(v6.scope_id() == 7);
    assert(v6.address_bytes()[15] == byte(1));

    const auto valid_text = cx::TextView::check("127.0.0.1:65535");
    assert(valid_text);
    auto parsed4 = Endpoint::parse(*valid_text);
    assert(parsed4);
    assert(parsed4.value().family() == AddressFamily::ipv4);
    assert(parsed4.value().port() == 65535);
    const auto overflow_text = cx::TextView::check("127.0.0.1:65536");
    assert(overflow_text);
    auto bad_port = Endpoint::parse(*overflow_text);
    assert(!bad_port);

    std::array<char, 64> formatted{};
    const auto result = v4.format_into(formatted);
    assert(result.written == result.required);
    assert(std::string_view(formatted.data(), result.written) == "192.0.2.9:65535");
    std::array<char, 4> short_buffer{};
    const auto short_result = v4.format_into(short_buffer);
    assert(short_result.written <= short_buffer.size());
    assert(short_result.required == result.required);
}

void tcp_loopback_short_io_and_close() {
    auto listener_result = cx::net::listen(loopback4(0));
    assert(listener_result);
    auto listener = std::move(listener_result).value();
    auto endpoint_result = listener.local_endpoint();
    assert(endpoint_result);
    const Endpoint endpoint = endpoint_result.value();

    auto client_result = cx::net::connect(endpoint);
    assert(client_result);
    auto client = std::move(client_result).value();
    auto accepted_result = listener.accept();
    assert(accepted_result);
    auto accepted = std::move(accepted_result).value();

    const std::array<std::byte, 3> message{byte('a'), byte('b'), byte('c')};
    auto sent = client.write_some(message);
    assert(sent && sent.value() > 0 && sent.value() <= message.size());
    std::array<std::byte, 8> received{};
    auto read = accepted.read_some(received);
    assert(read && read.value().count == sent.value());
    assert(std::equal(message.begin(), message.begin() + static_cast<std::ptrdiff_t>(sent.value()), received.begin()));

    assert(client.shutdown_write());
    auto eof = accepted.read_some(received);
    assert(eof && eof.value().count == 0);
    assert(client.close());
    auto closed_option = client.set_nodelay(true);
    assert(!closed_option);
    assert(accepted.close());
    assert(listener.close());
}

void udp_loopback_boundaries_and_closed_option() {
    auto receiver_result = cx::net::bind_udp(loopback4(0));
    auto sender_result = cx::net::bind_udp(loopback4(0));
    assert(receiver_result && sender_result);
    auto receiver = std::move(receiver_result).value();
    auto sender = std::move(sender_result).value();
    auto receiver_endpoint = receiver.local_endpoint();
    assert(receiver_endpoint);

    const std::array<std::byte, 4> payload{byte(1), byte(2), byte(3), byte(4)};
    auto sent = sender.send_to(payload, receiver_endpoint.value());
    assert(sent && sent.value() == payload.size());
    std::array<std::byte, 4> exact{};
    auto received = receiver.recv_from(exact);
    assert(received && received.value().count == payload.size());
    assert(!received.value().truncated);
    assert(std::equal(payload.begin(), payload.end(), exact.begin()));

    const std::array<std::byte, 9> larger{byte(0), byte(1), byte(2), byte(3), byte(4), byte(5), byte(6), byte(7), byte(8)};
    sent = sender.send_to(larger, receiver_endpoint.value());
    assert(sent && sent.value() == larger.size());
    std::array<std::byte, 3> small{};
    received = receiver.recv_from(small);
    assert(received);
    assert(received.value().count <= small.size());
    assert(received.value().truncated);
    if (received.value().original_length_known) assert(received.value().original_length == larger.size());

    assert(receiver.close());
    assert(!receiver.set_read_timeout(std::chrono::milliseconds(1)));
    assert(sender.close());
}

} // namespace

int main() {
    endpoint_values_and_formatting();
    tcp_loopback_short_io_and_close();
    udp_loopback_boundaries_and_closed_option();
}
