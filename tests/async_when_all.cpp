// SPDX-License-Identifier: Apache-2.0
#include "cx/async/when_all.hpp"

#include <chrono>
#include <cstddef>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace cx::async;
using namespace std::chrono_literals;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Exception, class F>
void expect_throw(F&& function) {
    try {
        std::forward<F>(function)();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("expected exception was not thrown");
}

void check_sleep(std::expected<void, LoopError> result) {
    if (!result) throw WhenAllLoopError(result.error());
}

struct Lifetime {
    int& live;
    explicit Lifetime(int& count) : live(count) { ++live; }
    ~Lifetime() { --live; }
    Lifetime(const Lifetime&) = delete;
    Lifetime& operator=(const Lifetime&) = delete;
};

Task<int> delayed_value(EventLoop& loop, int value, int& started,
                       std::vector<int>& finished, std::chrono::milliseconds delay) {
    ++started;
    check_sleep(co_await loop.sleep_for(delay));
    finished.push_back(value);
    co_return value;
}

Task<void> delayed_void(EventLoop& loop, int& count) {
    ++count;
    check_sleep(co_await loop.sleep_for(0ms));
    ++count;
}

Task<std::unique_ptr<int>> owned_value(int value) {
    co_return std::make_unique<int>(value);
}

Task<int> failing_value(EventLoop& loop, const char* message, int& finished) {
    check_sleep(co_await loop.sleep_for(0ms));
    ++finished;
    throw std::runtime_error(message);
    co_return 0;
}

Task<void> sleeping_task(EventLoop& loop, int& live) {
    Lifetime lifetime(live);
    check_sleep(co_await loop.sleep_for(1h));
}

Task<void> stop_on_loop(EventLoop& loop, std::stop_source& source) {
    check_sleep(co_await loop.sleep_for(0ms));
    source.request_stop();
}

Task<void> halt_loop(EventLoop& loop) {
    check_sleep(co_await loop.sleep_for(0ms));
    loop.stop();
}

Task<void> token_sleep(EventLoop& loop, std::stop_token token, bool& cancelled) {
    auto result = co_await loop.sleep_for(1h, token);
    cancelled = !result && result.error() == LoopError::cancelled;
}

Task<void> request_token(EventLoop& loop, std::stop_source& source) {
    check_sleep(co_await loop.sleep_for(0ms));
    source.request_stop();
}

void test_order_and_start() {
    EventLoop loop;
    int started = 0;
    std::vector<int> finished;
    std::vector<Task<int>> tasks;
    tasks.push_back(delayed_value(loop, 1, started, finished, 20ms));
    tasks.push_back(delayed_value(loop, 2, started, finished, 0ms));
    tasks.push_back(delayed_value(loop, 3, started, finished, 0ms));
    auto results = when_all(loop, std::move(tasks));
    check(started == 3, "all tasks must start");
    check(results == std::vector<int>({1, 2, 3}), "results must retain input order");
    check(finished.size() == 3, "all tasks must finish");
    check(loop.stats().pending_timers == 0, "completed timers must be released");
}

void test_void_and_empty() {
    EventLoop loop;
    int count = 0;
    std::vector<Task<void>> tasks;
    tasks.push_back(delayed_void(loop, count));
    tasks.push_back(delayed_void(loop, count));
    when_all(loop, std::move(tasks));
    check(count == 4, "void tasks must complete");
    when_all(loop, std::vector<Task<void>>{});
    auto empty = when_all(loop, std::vector<Task<int>>{});
    check(empty.empty(), "empty input must return empty results");
}

void test_move_only() {
    EventLoop loop;
    std::vector<Task<std::unique_ptr<int>>> tasks;
    tasks.push_back(owned_value(11));
    tasks.push_back(owned_value(22));
    auto results = when_all(loop, std::move(tasks));
    check(results.size() == 2 && *results[0] == 11 && *results[1] == 22,
          "move-only results must be owned by the caller");
}

void test_exceptions() {
    EventLoop loop;
    int finished = 0;
    std::vector<Task<int>> tasks;
    tasks.push_back(failing_value(loop, "first", finished));
    tasks.push_back(failing_value(loop, "second", finished));
    try {
        (void)when_all(loop, std::move(tasks));
        throw std::logic_error("missing task exception");
    } catch (const std::runtime_error& error) {
        check(std::string(error.what()) == "first", "first input failure must be reported");
    }
    check(finished == 2, "all tasks must finish before reporting failure");
}

void test_cancellation_and_lifetime() {
    EventLoop loop;
    std::stop_source source;
    int live = 0;
    std::vector<Task<void>> tasks;
    tasks.push_back(sleeping_task(loop, live));
    tasks.push_back(sleeping_task(loop, live));
    tasks.push_back(stop_on_loop(loop, source));
    expect_throw<WhenAllCancelled>([&] {
        when_all(loop, std::move(tasks), source.get_token());
    });
    check(live == 0, "cancellation must destroy suspended frames");
    check(loop.stats().pending_timers == 0, "abandoned sleep timers must be removed");
    auto drained = loop.run_until_idle();
    check(drained.has_value(), "loop must remain usable after cancellation");

    std::vector<Task<void>> pre_cancelled;
    pre_cancelled.push_back(sleeping_task(loop, live));
    expect_throw<WhenAllCancelled>([&] {
        when_all(loop, std::move(pre_cancelled), source.get_token());
    });
    check(live == 0, "pre-cancelled tasks must not start");
}

void test_task_cooperative_stop() {
    EventLoop loop;
    std::stop_source source;
    bool cancelled = false;
    std::vector<Task<void>> tasks;
    tasks.push_back(token_sleep(loop, source.get_token(), cancelled));
    tasks.push_back(request_token(loop, source));
    when_all(loop, std::move(tasks));
    check(cancelled, "task must observe its own stop token");
    check(loop.stats().pending_timers == 0, "cancelled sleep must release its timer");
}

void test_stopped_loop() {
    EventLoop loop;
    int live = 0;
    std::vector<Task<void>> tasks;
    tasks.push_back(sleeping_task(loop, live));
    tasks.push_back(halt_loop(loop));
    try {
        when_all(loop, std::move(tasks));
        throw std::logic_error("missing loop error");
    } catch (const WhenAllLoopError& error) {
        check(error.error() == LoopError::stopped, "stopped loop must be reported");
    }
    check(live == 0, "loop failure must destroy owned frames");
}

void test_admission() {
    EventLoop loop;
    int count = 0;
    std::vector<Task<void>> tasks;
    tasks.push_back(delayed_void(loop, count));
    expect_throw<std::length_error>([&] { when_all(loop, std::move(tasks), {}, 0); });
    check(count == 0, "rejected tasks must not start");

    std::vector<Task<void>> invalid;
    invalid.push_back(delayed_void(loop, count));
    invalid.emplace_back();
    expect_throw<std::logic_error>([&] { when_all(loop, std::move(invalid)); });
    check(count == 0, "invalid input must be detected before starting tasks");

    std::vector<Task<void>> started;
    started.push_back(delayed_void(loop, count));
    started.front().start();
    expect_throw<std::logic_error>([&] { when_all(loop, std::move(started)); });
    check(loop.stats().pending_timers == 0, "rejected started task must release its timer");
}

} // namespace

int main() {
    try {
        test_order_and_start();
        test_void_and_empty();
        test_move_only();
        test_exceptions();
        test_cancellation_and_lifetime();
        test_task_cooperative_stop();
        test_stopped_loop();
        test_admission();
    } catch (const std::exception& error) {
        std::cerr << "async_when_all: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
