// SPDX-License-Identifier: Apache-2.0
#include "cx/net.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stop_token>
#include <utility>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

cx::net::Endpoint loopback(std::uint16_t port) {
    return cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, port);
}

void immediate_timeout_and_stop() {
    auto result = cx::net::listen(loopback(0));
    assert(result);
    auto listener = std::move(result).value();
    auto timeout = listener.accept_until(Clock::now());
    assert(!timeout && timeout.error().code == "timeout");
    assert(timeout.error().operation == "accept_until");
    assert(timeout.error().native_error == 0);

    std::stop_source stop;
    stop.request_stop();
    auto cancelled = listener.accept_until(Clock::now() + 5s, stop.get_token());
    assert(!cancelled && cancelled.error().code == "cancelled");
    auto expired = listener.accept_until(Clock::now(), stop.get_token());
    assert(!expired && expired.error().code == "cancelled");

    auto waited = listener.accept_until(Clock::now() + 10ms);
    assert(!waited && waited.error().code == "timeout");
    assert(listener.close());
    auto closed = listener.accept_until(Clock::now() + 1s);
    assert(!closed && closed.error().code == "closed");
}

void accepted_connection_ownership() {
    auto result = cx::net::listen(loopback(0));
    assert(result);
    auto listener = std::move(result).value();
    auto endpoint = listener.local_endpoint();
    assert(endpoint);

    auto connected = cx::net::connect(endpoint.value());
    assert(connected);
    auto client = std::move(connected).value();
    // A cancelled operation must leave the queued connection available.
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = listener.accept_until(Clock::now() + 5s, stop.get_token());
    assert(!cancelled && cancelled.error().code == "cancelled");
    auto accepted_result = listener.accept_until(Clock::now() + 5s);
    assert(accepted_result);
    auto accepted = std::move(accepted_result).value();
    assert(listener.close());

    const std::array<std::byte, 1> message{std::byte{42}};
    auto sent = client.write_some(message);
    assert(sent && sent.value() == 1);
    std::array<std::byte, 1> received{};
    auto read = accepted.read_some(received);
    assert(read && read.value().count == 1 && received == message);
    assert(client.shutdown_write());
    auto eof = accepted.read_some(received);
    assert(eof && eof.value().count == 0);
    assert(accepted.close());
    assert(client.close());
}

void listener_reusable_after_timeout() {
    auto result = cx::net::listen(loopback(0));
    assert(result);
    auto listener = std::move(result).value();
    auto endpoint = listener.local_endpoint();
    assert(endpoint);
    auto timeout = listener.accept_until(Clock::now() + 10ms);
    assert(!timeout && timeout.error().code == "timeout");
    auto client = cx::net::connect(endpoint.value());
    assert(client);
    auto accepted = listener.accept();
    assert(accepted);
    assert(accepted.value().close());
    assert(client.value().close());
    assert(listener.close());
}

} // namespace

int main() {
    immediate_timeout_and_stop();
    accepted_connection_ownership();
    listener_reusable_after_timeout();
}
