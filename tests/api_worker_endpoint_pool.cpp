// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_endpoint_pool.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <thread>
#include <vector>

namespace {

cx::net::Endpoint ipv4_loopback(unsigned int last_octet, std::uint16_t port) {
    return cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, static_cast<std::byte>(last_octet)}, port);
}

cx::net::Endpoint ipv6_loopback(std::uint16_t port) {
    std::array<std::byte, 16> address{};
    address[15] = std::byte{1};
    return cx::net::Endpoint::from_ipv6(address, port);
}

} // namespace

int main() {
    cx::api::WorkerEndpointPool pool;

    assert(!pool.acquire_next());
    assert(pool.ready_endpoints().empty());

    const auto first = ipv4_loopback(1, 41001);
    const auto second = ipv6_loopback(41002);
    assert(pool.publish(3, first));
    assert(pool.publish(8, second));

    auto snapshot = pool.ready_endpoints();
    assert(snapshot.size() == 2);
    assert(snapshot[0].index == 3 && snapshot[0].endpoint == first);
    assert(snapshot[1].index == 8 && snapshot[1].endpoint == second);

    auto acquired = pool.acquire_next();
    assert(acquired && acquired->index == 3 && acquired->endpoint == first);
    acquired = pool.acquire_next();
    assert(acquired && acquired->index == 8 && acquired->endpoint == second);
    acquired = pool.acquire_next();
    assert(acquired && acquired->index == 3);

    // Replacement takes effect immediately while retaining the same index.
    const auto replacement = ipv4_loopback(2, 41003);
    assert(pool.publish(3, replacement));
    assert(pool.ready_endpoints()[0].endpoint == replacement);

    assert(pool.unpublish(3));
    assert(!pool.unpublish(3));
    acquired = pool.acquire_next();
    assert(acquired && acquired->index == 8);

    // Rejoining an index puts it back in its stable sorted position.
    assert(pool.publish(3, first));
    acquired = pool.acquire_next();
    assert(acquired && acquired->index == 3);

    assert(!pool.publish(10, ipv4_loopback(1, 0)));
    assert(!pool.publish(10, cx::net::Endpoint::from_ipv4(
        {std::byte{192}, std::byte{0}, std::byte{2}, std::byte{1}}, 41004)));
    assert(!pool.publish(10, cx::net::Endpoint::from_ipv6({}, 41005)));

    // Exercise simultaneous acquisitions and snapshots. Every acquisition is
    // serialized by the pool and returns one of the two currently ready items.
    std::vector<std::thread> callers;
    for (int thread_index = 0; thread_index < 4; ++thread_index) {
        callers.emplace_back([&pool] {
            for (int i = 0; i < 1000; ++i) {
                const auto item = pool.acquire_next();
                assert(item && (item->index == 3 || item->index == 8));
                const auto ready = pool.ready_endpoints();
                assert(ready.size() == 2);
            }
        });
    }
    for (auto& caller : callers) caller.join();
}
