// SPDX-License-Identifier: Apache-2.0
#include <cx/test/async.hpp>

#include <chrono>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>

namespace {
using namespace std::chrono_literals;
using cx::async::EventLoop;
using cx::async::Task;
using cx::test::AsyncOptions;
using cx::test::Context;

Task<void> sleep_success(EventLoop& loop, std::stop_token stop, bool& finished) {
    auto result = co_await loop.sleep_for(1ms, stop);
    if (!result) throw std::runtime_error("sleep failed");
    finished = true;
}

Task<std::unique_ptr<int>> value_success(EventLoop& loop, std::stop_token stop) {
    auto result = co_await loop.sleep_for(1ms, stop);
    if (!result) throw std::runtime_error("sleep failed");
    co_return std::make_unique<int>(42);
}

Task<void> throw_after_sleep(EventLoop& loop, std::stop_token stop) {
    (void)co_await loop.sleep_for(1ms, stop);
    throw std::runtime_error("expected async exception");
}

Task<void> exceed_budget(EventLoop& loop, std::stop_token stop, bool& destroyed) {
    struct Guard {
        bool& destroyed;
        ~Guard() { destroyed = true; }
    } guard{destroyed};
    (void)co_await loop.sleep_for(0ms, stop);
    (void)co_await loop.sleep_for(1h, stop);
}

Task<void> cancel_from_loop(EventLoop& loop, std::stop_token stop,
                           std::stop_source& external, bool& destroyed) {
    struct Guard {
        bool& destroyed;
        ~Guard() { destroyed = true; }
    } guard{destroyed};
    auto posted = loop.post([&external] { external.request_stop(); });
    if (!posted) throw std::runtime_error("post failed");
    (void)co_await loop.sleep_for(1h, stop);
}

const cx::test::Event* assertion_with_message(const cx::test::TestResult& result,
                                               const std::string& text) {
    for (const auto& event : result.events) {
        if (event.kind == cx::test::EventKind::assertion && !event.passed &&
            event.message.find(text) != std::string::npos) return &event;
    }
    return nullptr;
}

} // namespace

CX_TEST("async", "sleep and value tasks") {
    cx::test::Registry registry;
    bool finished = false;
    registry.add_function("inner", "sleep", [&](Context& context) {
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            return sleep_success(loop, stop, finished);
        });
    });
    registry.add_function("inner", "value", [](Context& context) {
        cx::test::check_async(context, value_success);
    });
    auto result = cx::test::Runner{}.run(registry);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 2);
    CX_CHECK(finished);
}

CX_TEST("async", "exception becomes assertion") {
    cx::test::Registry registry;
    registry.add_function("inner", "exception", [](Context& context) {
        cx::test::check_async(context, throw_after_sleep);
    });
    auto result = cx::test::Runner{}.run(registry);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1);
    CX_CHECK(assertion_with_message(result.tests.front(), "expected async exception") != nullptr);
}

CX_TEST("async", "callback budget destroys suspended task") {
    cx::test::Registry registry;
    bool destroyed = false;
    registry.add_function("inner", "budget", [&](Context& context) {
        AsyncOptions options;
        options.max_callbacks = 1;
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            return exceed_budget(loop, stop, destroyed);
        }, options);
    });
    auto result = cx::test::Runner{}.run(registry);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1);
    CX_CHECK(assertion_with_message(result.tests.front(), "callback budget exhausted") != nullptr);
    CX_CHECK(destroyed);
}

CX_TEST("async", "context cancellation destroys suspended task") {
    cx::test::Registry registry;
    std::stop_source external;
    bool destroyed = false;
    registry.add_function("inner", "cancel", [&](Context& context) {
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            return cancel_from_loop(loop, stop, external, destroyed);
        });
    });
    cx::test::RunOptions options;
    options.stop = external.get_token();
    auto result = cx::test::Runner{}.run(registry, options);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(assertion_with_message(result.tests.front(), "async task cancelled") != nullptr);
    CX_CHECK(destroyed);
}

CX_TEST("async", "timeout destroys suspended task") {
    cx::test::Registry registry;
    bool destroyed = false;
    registry.add_function("inner", "timeout", [&](Context& context) {
        AsyncOptions options;
        options.timeout = 5ms;
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            return exceed_budget(loop, stop, destroyed);
        }, options);
    });
    auto result = cx::test::Runner{}.run(registry);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1);
    CX_CHECK(assertion_with_message(result.tests.front(), "timed out") != nullptr);
    CX_CHECK(destroyed);
}

CX_TEST("async", "invalid task and options") {
    cx::test::Registry registry;
    registry.add_function("inner", "empty", [](Context& context) {
        cx::test::check_async(context, [](EventLoop&, std::stop_token) { return Task<void>{}; });
    });
    registry.add_function("inner", "options", [](Context& context) {
        AsyncOptions options;
        options.max_callbacks = 0;
        cx::test::check_async(context, value_success, options);
    });
    auto result = cx::test::Runner{}.run(registry);
    CX_REQUIRE(result.tests.size() == 2);
    CX_CHECK(result.failed == 2);
    CX_CHECK(assertion_with_message(result.tests[0], "empty task") != nullptr);
    CX_CHECK(assertion_with_message(result.tests[1], "must be positive") != nullptr);
}

CX_TEST("async", "exact callback budget and deadline creation failure") {
    cx::test::Registry local;
    bool finished = false;
    int factories = 0;
    CX_REQUIRE(local.add_function("inner", "exact", [&](Context& context) {
        AsyncOptions options;
        options.max_callbacks = 1;
        options.timeout = 10s;
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            ++factories;
            return sleep_success(loop, stop, finished);
        }, options);
    }));
    CX_REQUIRE(local.add_function("inner", "no-deadline", [&](Context& context) {
        AsyncOptions options;
        options.loop_config.max_timers = 0;
        cx::test::check_async(context, [&](EventLoop& loop, std::stop_token stop) {
            ++factories;
            return sleep_success(loop, stop, finished);
        }, options);
    }));
    const auto result = cx::test::Runner{}.run(local);
    CX_REQUIRE(result.tests.size() == 2);
    CX_CHECK(result.passed == 1 && result.failed == 1);
    CX_CHECK(result.tests[0].status == cx::test::Status::passed);
    CX_CHECK(assertion_with_message(result.tests[1], "cannot schedule async deadline") != nullptr);
    CX_CHECK(finished && factories == 1); // Failed deadline never starts its factory.
}
