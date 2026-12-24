// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/named_latch.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <string>

TEST_CASE("named latch shares count and releases waiters", "[ipc][named_latch]") {
    const auto name = std::string("cx.test.named_latch.explicit.unique.local.20261223");
    auto owner = cx::ipc::NamedLatch::create(name, 2);
    REQUIRE(owner);
    auto peer = cx::ipc::NamedLatch::open(name);
    REQUIRE(peer);

    REQUIRE(owner->count().value() == 2);
    REQUIRE_FALSE(peer->wait_for(std::chrono::milliseconds(0)).value());
    REQUIRE(peer->count_down());
    REQUIRE(owner->count().value() == 1);
    REQUIRE_FALSE(owner->wait_for(std::chrono::milliseconds(0)).value());
    REQUIRE(owner->count_down(8));
    REQUIRE(peer->count().value() == 0);
    REQUIRE(peer->wait_for(std::chrono::milliseconds(0)).value());
    REQUIRE(owner->count_down(1));
    REQUIRE(owner->wait_for(std::chrono::milliseconds(0)).value());
}
