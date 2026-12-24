// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/named_event.hpp>
#include <chrono>
#include <cstdlib>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

void require(bool condition) {
    if (!condition) std::abort();
}

std::string local_name() {
    std::random_device random;
    return "test." + std::to_string(random()) + "." + std::to_string(random());
}

void expect_wait(NamedEvent& event, bool expected) {
    auto result = event.wait_for(0ms);
    require(result.has_value() && *result == expected);
}

void test_mode(EventReset mode) {
    auto name = local_name();
    auto created = NamedEvent::create(name, mode);
    require(created.has_value());
    NamedEvent owner = std::move(*created);
    require(owner.valid() && !created->valid());

    auto duplicate = NamedEvent::create(name, mode, true);
    require(!duplicate && duplicate.error().code == ErrorCode::already_exists);
    auto opened = NamedEvent::open(name, mode);
    require(opened.has_value());
    NamedEvent peer = std::move(*opened);
    expect_wait(owner, false);
    require(owner.signal().has_value());
    expect_wait(peer, true);
    expect_wait(owner, mode == EventReset::manual);
    require(peer.reset().has_value());
    expect_wait(owner, false);

    auto timeout = peer.wait_for(25ms);
    require(timeout.has_value() && !*timeout);
    std::stop_source stopped;
    stopped.request_stop();
    auto cancelled = peer.wait_for(1s, stopped.get_token());
    require(!cancelled && cancelled.error().code == ErrorCode::interrupted);

    std::stop_source source;
    std::jthread canceller([&source] {
        std::this_thread::sleep_for(30ms);
        source.request_stop();
    });
    auto interrupted = peer.wait_for(5s, source.get_token());
    require(!interrupted && interrupted.error().code == ErrorCode::interrupted);
    canceller.join();

    owner.close();
    require(!owner.valid());
    auto closed = owner.signal();
    require(!closed && closed.error().code == ErrorCode::closed);
    require(peer.signal().has_value());
    expect_wait(peer, true);
    peer.close();
    auto missing = NamedEvent::open(name, mode);
    require(!missing && missing.error().code == ErrorCode::not_found);
}

void test_initial_and_move() {
    auto created = NamedEvent::create(local_name(), EventReset::manual, true);
    require(created.has_value());
    NamedEvent event;
    event = std::move(*created);
    require(event.valid() && !created->valid());
    expect_wait(event, true);
    auto invalid_timeout = event.wait_for(-1ms);
    require(!invalid_timeout && invalid_timeout.error().code == ErrorCode::limit);
    event.close();
    auto closed = event.wait_for(0ms);
    require(!closed && closed.error().code == ErrorCode::closed);
}
} // namespace

int main() {
    auto invalid = NamedEvent::create("Global\\invalid", EventReset::manual);
    require(!invalid && invalid.error().code == ErrorCode::invalid_endpoint);
    test_mode(EventReset::manual);
    test_mode(EventReset::automatic);
    test_initial_and_move();
}
