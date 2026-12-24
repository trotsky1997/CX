// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/named_event.hpp"

#ifdef __linux__
#include <atomic>
#include <cassert>
#include <unistd.h>
#include <chrono>
#include <stop_token>
#include <string>
#include <thread>

// Source-only test cases for the Linux named event contract. The harness may
// adapt these functions to its assertion framework without running them here.
namespace cx::ipc::tests {

void named_event_manual_retains_signal() {
    const auto name = "test-manual-" + std::to_string(::getpid());
    auto owner = NamedEvent::create(name, EventReset::manual, true);
    assert(owner);
    auto peer = NamedEvent::open(name, EventReset::manual);
    assert(peer);
    auto first = peer->wait_for(std::chrono::milliseconds(0));
    auto second = peer->wait_for(std::chrono::milliseconds(0));
    if (!first || !*first || !second || !*second) std::terminate();
    if (!peer->reset()) std::terminate();
    auto cleared = peer->wait_for(std::chrono::milliseconds(0));
    if (!cleared || *cleared) std::terminate();
}

void named_event_automatic_consumes_signal() {
    const auto name = "test-auto-" + std::to_string(::getpid());
    auto owner = NamedEvent::create(name, EventReset::automatic, true);
    assert(owner);
    auto peer = NamedEvent::open(name, EventReset::automatic);
    assert(peer);
    auto first = peer->wait_for(std::chrono::milliseconds(0));
    auto second = peer->wait_for(std::chrono::milliseconds(0));
    if (!first || !*first || !second || *second) std::terminate();
}

void named_event_wakes_waiter_and_cancels() {
    const auto name = "test-wake-" + std::to_string(::getpid());
    auto owner = NamedEvent::create(name, EventReset::automatic);
    assert(owner);
    auto peer = NamedEvent::open(name, EventReset::automatic);
    assert(peer);
    std::atomic<bool> woke{false};
    std::thread waiter([&] { auto result = peer->wait_for(std::chrono::seconds(2)); woke = result && *result; });
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (!owner->signal()) std::terminate();
    waiter.join();
    if (!woke) std::terminate();
    std::stop_source source;
    source.request_stop();
    auto cancelled = peer->wait_for(std::chrono::seconds(1), source.get_token());
    if (cancelled || cancelled.error().code != ErrorCode::interrupted) std::terminate();
}

} // namespace cx::ipc::tests
int main() {
    cx::ipc::tests::named_event_manual_retains_signal();
    cx::ipc::tests::named_event_automatic_consumes_signal();
    cx::ipc::tests::named_event_wakes_waiter_and_cancels();
}
#endif
