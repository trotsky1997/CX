// SPDX-License-Identifier: Apache-2.0
// Illustrative synchronous loopback usage. This example is source-only and untested.
#include "cx/net/tcp.hpp"
#include "cx/net/udp.hpp"

#include <array>
#include <cstddef>

int main() {
    using namespace cx::net;
    const std::array<std::byte, 4> loopback{std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}};
    auto address = Endpoint::from_ipv4(loopback, 0);
    auto listener = listen(address);
    if (!listener) return 1;
    auto bound = listener->local_endpoint();
    if (!bound) return 1;

    auto client = connect(*bound);
    if (!client) return 1;
    auto server = listener->accept();
    if (!server) return 1;

    const std::array<std::byte, 4> message{std::byte{'p'}, std::byte{'i'}, std::byte{'n'}, std::byte{'g'}};
    auto sent = client->write_some(message);
    if (!sent || *sent != message.size()) return 1;
    std::array<std::byte, 16> received{};
    auto read = server->read_some(received);
    if (!read || read->count != message.size()) return 1;

    auto udp = bind_udp(address);
    if (!udp) return 1;
    auto udp_bound = udp->local_endpoint();
    if (!udp_bound) return 1;
    auto datagram_sent = udp->send_to(message, *udp_bound);
    if (!datagram_sent || *datagram_sent != message.size()) return 1;
    auto datagram = udp->recv_from(received);
    if (!datagram || datagram->count != message.size()) return 1;
    return 0;
}
