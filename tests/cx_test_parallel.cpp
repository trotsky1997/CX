// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/test/parallel.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace cx::test;

struct Counts {
    std::atomic<int> active{0}, peak{0}, constructed{0}, destroyed{0};
};
struct IndependentFixture final : Fixture {
    Counts& counts;
    bool initialized = false;
    explicit IndependentFixture(Counts& c) : counts(c) { ++counts.constructed; }
    ~IndependentFixture() override { ++counts.destroyed; }
    void set_up(Context& ctx) override {
        CX_CHECK(!initialized);
        CX_CHECK(active_context() == &ctx);
        initialized = true;
    }
    void body(Context& ctx) override {
        CX_CHECK(initialized);
        CX_CHECK(active_context() == &ctx);
        const int active = ++counts.active;
        int peak = counts.peak.load();
        while (peak < active && !counts.peak.compare_exchange_weak(peak, active)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        --counts.active;
    }
    void tear_down(Context& ctx) override {
        CX_CHECK(initialized);
        CX_CHECK(active_context() == &ctx);
        initialized = false;
    }
};

CX_TEST("ParallelRunner", "IndependentFixturesAndStableOrder") {
    Counts counts;
    Registry registry;
    for (const char* name : {"d", "b", "a", "c"}) {
        CX_REQUIRE(registry.add({{"parallel", name, stable_id("parallel", name), {}, {}},
            [&] { return std::make_unique<IndependentFixture>(counts); }}));
    }
    int filter_calls = 0;
    RunOptions options;
    options.repeat = 3;
    options.filter = [&](const TestInfo&) { ++filter_calls; return true; };
    auto result = ParallelRunner(2).run(registry, options);
    CX_REQUIRE(result.ok());
    CX_REQUIRE(result.tests.size() == 12);
    CX_CHECK(result.selected == 4);
    CX_CHECK(result.passed == 12);
    CX_CHECK(filter_calls == 4);
    CX_CHECK(counts.constructed == 12);
    CX_CHECK(counts.destroyed == 12);
    CX_CHECK(counts.active == 0);
    CX_CHECK(counts.peak >= 1 && counts.peak <= 2);
    const std::vector<std::string> names{"a", "b", "c", "d"};
    for (std::size_t i = 0; i < result.tests.size(); ++i) {
        const auto& test = result.tests[i];
        CX_CHECK(test.info.name == names[i / 3]);
        CX_CHECK(test.repetition == i % 3);
        CX_CHECK(test.setup_completed && test.body_completed && test.teardown_completed);
    }
}

CX_TEST("ParallelRunner", "Two workers overlap while reports retain order") {
    Registry registry;
    std::mutex mutex;
    std::condition_variable changed;
    bool first_entered = false, second_observed = false;
    std::vector<std::string> body_order;
    CX_REQUIRE(registry.add_function("parallel", "a", [&](Context& ctx) {
        std::unique_lock lock(mutex);
        first_entered = true;
        changed.notify_all();
        ctx.require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return second_observed; }),
                    "a second worker entered while first body was waiting");
        body_order.emplace_back("a");
    }));
    CX_REQUIRE(registry.add_function("parallel", "b", [&](Context& ctx) {
        std::unique_lock lock(mutex);
        ctx.require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return first_entered; }),
                    "first worker was active before completing second body");
        body_order.emplace_back("b");
        second_observed = true;
        changed.notify_all();
    }));
    const auto result = ParallelRunner(2).run(registry);
    CX_REQUIRE(result.ok() && result.tests.size() == 2);
    CX_CHECK((body_order == std::vector<std::string>{"b", "a"}));
    CX_CHECK(result.tests[0].info.name == "a");
    CX_CHECK(result.tests[1].info.name == "b");
    CX_CHECK(result.passed == 2);
}

CX_TEST("ParallelRunner", "FailFastStopsNewJobs") {
    Registry registry;
    std::atomic<int> calls{0};
    CX_REQUIRE(registry.add_function("parallel", "a", [&](Context& ctx) {
        ++calls;
        ctx.fail("expected failure");
    }));
    CX_REQUIRE(registry.add_function("parallel", "b", [&](Context&) { ++calls; }));
    RunOptions options;
    options.fail_fast = true;
    options.repeat = 3;
    auto result = ParallelRunner(1).run(registry, options);
    CX_CHECK(result.error.empty());
    CX_CHECK(result.failed == 1);
    CX_CHECK(result.tests.size() == 1);
    CX_CHECK(calls == 1);
    options.fail_fast = false;
    result = ParallelRunner(2).run(registry, options);
    CX_CHECK(result.failed == 3);
    CX_CHECK(result.passed == 3);
    CX_CHECK(calls == 7);
}

CX_TEST("ParallelRunner", "FilteringAndErrors") {
    Registry registry;
    CX_REQUIRE(registry.add_function("parallel", "a", [](Context&) {}));
    CX_REQUIRE(registry.add_function("parallel", "b", [](Context& ctx) { ctx.skip("expected skip"); }));
    RunOptions options;
    int calls = 0;
    options.filter = [&](const TestInfo& info) { ++calls; return info.name == "b"; };
    auto result = ParallelRunner(4).run(registry, options);
    CX_CHECK(result.ok());
    CX_CHECK(result.selected == 1 && result.skipped == 1);
    CX_CHECK(calls == 2);
    result = ParallelRunner(0).run(registry);
    CX_CHECK(result.exit_code() == 2);
    CX_CHECK(!result.error.empty());
    options.filter = [](const TestInfo&) -> bool { throw std::runtime_error("filter failure"); };
    result = ParallelRunner(2).run(registry, options);
    CX_CHECK(result.exit_code() == 2);
    CX_CHECK(!result.error.empty());
}

CX_TEST("ParallelRunner", "RegistrationIssuesReportedOnce") {
    Registry registry;
    auto body = [](Context&) {};
    CX_REQUIRE(registry.add_function("parallel", "duplicate", body));
    (void)registry.add_function("parallel", "duplicate", body);
    const auto count = registry.issues().size();
    CX_REQUIRE(count != 0);
    RunOptions options;
    options.repeat = 4;
    auto result = ParallelRunner(3).run(registry, options);
    CX_CHECK(result.registration_issues.size() == count);
    CX_CHECK(result.exit_code() == 2);
}
} // namespace

int main() {
    const auto result = cx::test::run();
    for (const auto& test : result.tests) if (test.status == cx::test::Status::failed)
        for (const auto& event : test.events) if (!event.passed)
            std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
    return result.exit_code();
}
