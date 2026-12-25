// SPDX-License-Identifier: Apache-2.0
#include "cx/test/scoped_fixture.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

struct TraceFixture final : Fixture {
    std::vector<std::string>* trace;
    std::string name;
    bool fail_teardown = false;
    bool fail_setup = false;

    TraceFixture(std::vector<std::string>& output, std::string label, bool fail = false)
        : trace(&output), name(std::move(label)), fail_teardown(fail) {}
    void set_up(Context& context) override {
        trace->push_back("setup:" + name);
        if (fail_setup) context.fail("setup failed:" + name);
    }
    void body(Context&) override {}
    void tear_down(Context&) override {
        trace->push_back("teardown:" + name);
        if (fail_teardown) throw std::runtime_error(name);
    }
};

FixtureFactory trace_factory(std::vector<std::string>& trace, std::string name, bool fail = false) {
    return [&trace, name = std::move(name), fail] {
        return std::make_unique<TraceFixture>(trace, name, fail);
    };
}
} // namespace

CX_TEST("ScopedFixture", "runner runs hooks and cleans up in reverse setup order") {
    std::vector<std::string> trace;
    Registry local;
    const auto wrapper = scoped_fixture({trace_factory(trace, "first"), trace_factory(trace, "second")});
    local.add(TestCase{TestInfo{"ScopedFixture", "nested", stable_id("ScopedFixture", "nested"),
                                SourceLocation::current(), {}}, wrapper});

    const auto result = Runner{}.run(local);
    CX_CHECK(result.ok());
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "setup:second",
                                                "teardown:second", "teardown:first"}));
}

CX_TEST("ScopedFixture", "records each cleanup error and continues reverse cleanup") {
    std::vector<std::string> trace;
    Registry local;
    const auto wrapper = scoped_fixture({trace_factory(trace, "first", true),
                                         trace_factory(trace, "second", true)});
    local.add(TestCase{TestInfo{"ScopedFixture", "errors", stable_id("ScopedFixture", "errors"),
                                SourceLocation::current(), {}}, wrapper});

    const auto result = Runner{}.run(local);
    CX_CHECK(result.failed == 1);
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "setup:second",
                                                "teardown:second", "teardown:first"}));
    CX_CHECK(result.tests.size() == 1);
    if (!result.tests.empty()) CX_CHECK(result.tests.front().events.size() == 2);
}

CX_TEST("ScopedFixture", "partial setup gates later resources and cleans entered resources") {
    std::vector<std::string> trace;
    Registry local;
    FixtureFactory second = [&] {
        auto fixture = std::make_unique<TraceFixture>(trace, "second");
        fixture->fail_setup = true;
        return fixture;
    };
    int later_constructed = 0;
    FixtureFactory later = [&] {
        ++later_constructed;
        return std::make_unique<TraceFixture>(trace, "later");
    };
    const auto wrapper = scoped_fixture({trace_factory(trace, "first"), second, later});
    CX_REQUIRE(local.add(TestCase{TestInfo{"ScopedFixture", "partial",
                stable_id("ScopedFixture", "partial"), SourceLocation::current(), {}}, wrapper}));
    auto result = Runner{}.run(local);
    CX_REQUIRE(result.tests.size() == 1);
    const auto& test = result.tests.front();
    CX_CHECK(result.failed == 1 && test.setup_started && test.setup_completed);
    CX_CHECK(!test.body_started && test.teardown_started && test.teardown_completed);
    CX_CHECK(later_constructed == 0);
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "setup:second",
                                                "teardown:second", "teardown:first"}));
    CX_REQUIRE(test.events.size() == 1);
    CX_CHECK(test.events[0].phase == Phase::setup);
    CX_CHECK(test.events[0].message == "setup failed:second");
}

CX_TEST("ScopedFixture", "construction failure cleans only already created resources") {
    std::vector<std::string> trace;
    Registry local;
    FixtureFactory failing = [&]() -> std::unique_ptr<Fixture> {
        trace.push_back("construct:second");
        throw std::runtime_error("construct error");
    };
    int later_constructed = 0;
    FixtureFactory later = [&] {
        ++later_constructed;
        return std::make_unique<TraceFixture>(trace, "later");
    };
    const auto wrapper = scoped_fixture({trace_factory(trace, "first"), failing, later});
    CX_REQUIRE(local.add(TestCase{TestInfo{"ScopedFixture", "construction",
                stable_id("ScopedFixture", "construction"), SourceLocation::current(), {}}, wrapper}));
    auto result = Runner{}.run(local);
    CX_REQUIRE(result.tests.size() == 1);
    const auto& test = result.tests.front();
    CX_CHECK(result.failed == 1 && !test.body_started && test.teardown_completed);
    CX_CHECK(later_constructed == 0);
    CX_CHECK(trace == std::vector<std::string>({"setup:first", "construct:second", "teardown:first"}));
    CX_REQUIRE(test.events.size() == 1);
    CX_CHECK(test.events[0].phase == Phase::setup);
    CX_CHECK(test.events[0].message == "scoped fixture construction threw: construct error");
}
