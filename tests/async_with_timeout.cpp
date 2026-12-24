// SPDX-License-Identifier: Apache-2.0

#include "../support/cx/async/with_timeout.hpp"

#include <chrono>
#include <coroutine>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <utility>

namespace {

using namespace cx::async;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Task<int> integer_task() {
    co_return 42;
}

Task<std::unique_ptr<int>> move_only_task() {
    co_return std::make_unique<int>(17);
}

Task<void> void_task(bool& completed) {
    completed = true;
    co_return;
}

struct Lifetime {
    int& count;
    explicit Lifetime(int& count_) : count(count_) { ++count; }
    ~Lifetime() { --count; }
};

Task<void> suspended_task(int& live, bool& started) {
    Lifetime lifetime(live);
    started = true;
    co_await std::suspend_always{};
}

Task<void> throwing_task() {
    throw std::runtime_error("task failure");
    co_return;
}

void test_values() {
    EventLoop loop;
    auto integer = with_timeout(loop, integer_task(), 10s);
    require(integer.has_value() && *integer == 42, "integer result");

    auto pointer = with_deadline(loop, move_only_task(),
                                std::chrono::steady_clock::now() + 10s);
    require(pointer.has_value() && *pointer && **pointer == 17, "move-only result");

    bool completed = false;
    auto empty = with_timeout(loop, void_task(completed), 10s);
    require(empty.has_value() && completed, "void result");
}

void test_expired_deadline() {
    EventLoop loop;
    int live = 0;
    bool started = false;
    auto result = with_deadline(loop, suspended_task(live, started),
                                std::chrono::steady_clock::now() - 1s);
    require(!result && result.error() == TimeoutError::timed_out, "expired deadline");
    require(!started && live == 0, "expired task must not start");
}

void test_timeout_destroys_suspended_frame() {
    EventLoop loop;
    int live = 0;
    bool started = false;
    auto result = with_timeout(loop, suspended_task(live, started), 5ms);
    require(!result && result.error() == TimeoutError::timed_out, "timeout result");
    require(started && live == 0, "suspended frame must be destroyed");
}

void test_stop_before_start() {
    EventLoop loop;
    std::stop_source stop;
    stop.request_stop();
    int live = 0;
    bool started = false;
    auto result = with_timeout(loop, suspended_task(live, started), 10s, stop.get_token());
    require(!result && result.error() == TimeoutError::cancelled, "stop result");
    require(!started && live == 0, "cancelled task must not start");
}

void test_stop_during_loop_step() {
    EventLoop loop;
    std::stop_source stop;
    int live = 0;
    bool started = false;
    auto callback = loop.post([&stop] { stop.request_stop(); });
    require(static_cast<bool>(callback), "post cancellation callback");
    auto result = with_timeout(loop, suspended_task(live, started), 10s, stop.get_token());
    require(!result && result.error() == TimeoutError::cancelled, "stop during join");
    require(started && live == 0, "cancelled frame must be destroyed");
}

void test_exception() {
    EventLoop loop;
    bool caught = false;
    try {
        (void)with_timeout(loop, throwing_task(), 10s);
    } catch (const std::runtime_error& error) {
        caught = std::string(error.what()) == "task failure";
    }
    require(caught, "task exception must propagate");
}

void test_empty_task() {
    EventLoop loop;
    bool caught = false;
    try {
        (void)with_timeout(loop, Task<int>{}, 10s);
    } catch (const std::logic_error&) {
        caught = true;
    }
    require(caught, "empty task must be rejected");
}

} // namespace

int main() {
    test_values();
    test_expired_deadline();
    test_timeout_destroys_suspended_frame();
    test_stop_before_start();
    test_stop_during_loop_step();
    test_exception();
    test_empty_task();
}
