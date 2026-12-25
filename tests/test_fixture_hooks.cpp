// SPDX-License-Identifier: Apache-2.0
#include "cx/test/fixture_hooks.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

struct TraceFixture final : Fixture {
    std::vector<std::string>& trace;
    bool fail_setup;
    bool throw_teardown;
    TraceFixture(std::vector<std::string>& log, bool setup = false, bool teardown = false)
        : trace(log), fail_setup(setup), throw_teardown(teardown) { trace.push_back("construct"); }
    ~TraceFixture() override { trace.push_back("destroy"); }
    void set_up(Context& context) override {
        trace.push_back("setup");
        if (fail_setup) context.fail("setup failed");
    }
    void body(Context&) override { trace.push_back("unexpected fixture body"); }
    void tear_down(Context&) override {
        trace.push_back("teardown");
        if (throw_teardown) throw std::runtime_error("cleanup failed");
    }
};

CX_TEST("fixture_hooks", "fresh fixture per case and repetition") {
    std::vector<std::string> trace;
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("one", 1);
    cases.emplace_back("two", 2);
    FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace); };
    FixtureParameterBody<int> body = [&](Context&, Fixture&, const int& value) {
        trace.push_back(std::to_string(value));
    };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "test", std::move(cases), factory, body));
    RunOptions options;
    options.repeat = 2;
    auto result = run(registry, options);
    CX_CHECK(result.ok());
    CX_CHECK(result.passed == 4);
    CX_CHECK(trace.size() == 20);
    for (std::size_t i = 0; i + 4 < trace.size(); i += 5) {
        CX_CHECK(trace[i] == "construct");
        CX_CHECK(trace[i + 1] == "setup");
        CX_CHECK(trace[i + 2] == "1" || trace[i + 2] == "2");
        CX_CHECK(trace[i + 3] == "teardown");
        CX_CHECK(trace[i + 4] == "destroy");
    }
}

CX_TEST("fixture_hooks", "failed setup suppresses body and cleans up") {
    std::vector<std::string> trace;
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("case", 1);
    FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace, true); };
    FixtureParameterBody<int> body = [&](Context&, Fixture&, const int&) { trace.push_back("body"); };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "test", std::move(cases), factory, body));
    auto result = run(registry);
    CX_CHECK(result.failed == 1);
    const std::vector<std::string> expected{"construct", "setup", "teardown", "destroy"};
    CX_CHECK(trace == expected);
}

CX_TEST("fixture_hooks", "body and teardown exceptions are contained") {
    std::vector<std::string> trace;
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("case", 1);
    FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace, false, true); };
    FixtureParameterBody<int> body = [&](Context&, Fixture&, const int&) {
        trace.push_back("body");
        throw std::runtime_error("body failed");
    };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "test", std::move(cases), factory, body));
    auto result = run(registry);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1);
    CX_CHECK(result.tests.front().events.size() == 2);
    const std::vector<std::string> expected{"construct", "setup", "body", "teardown", "destroy"};
    CX_CHECK(trace == expected);
}

CX_TEST("fixture_hooks", "fatal assertion and skip both clean up") {
    std::vector<std::string> trace;
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("fatal", 0);
    cases.emplace_back("skip", 1);
    FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace); };
    FixtureParameterBody<int> body = [&](Context& context, Fixture&, const int& value) {
        trace.push_back("body");
        if (value == 0) context.require(false, "intentional failure");
        else context.skip("intentional skip");
        trace.push_back("unreachable");
    };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "test", std::move(cases), factory, body));
    auto result = run(registry);
    CX_CHECK(result.failed == 1);
    CX_CHECK(result.skipped == 1);
    const std::vector<std::string> expected{"construct", "setup", "body", "teardown", "destroy",
                                            "construct", "setup", "body", "teardown", "destroy"};
    CX_CHECK(trace == expected);
}

CX_TEST("fixture_hooks", "construction failure and null factory result") {
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("case", 1);
    FixtureFactory factory = []() -> std::unique_ptr<Fixture> { throw std::runtime_error("construction failed"); };
    FixtureParameterBody<int> body = [](Context& context, Fixture&, const int&) { context.fail("unexpected body"); };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "throws", std::move(cases), factory, body));
    std::vector<ParameterCase<int>> null_cases;
    null_cases.emplace_back("case", 2);
    FixtureFactory null_factory = [] { return std::unique_ptr<Fixture>{}; };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "null", std::move(null_cases), null_factory, body));
    auto result = run(registry);
    CX_CHECK(result.failed == 2);
    CX_CHECK(result.tests.size() == 2);
}

CX_TEST("fixture_hooks", "move-only parameter lifetime") {
    Registry registry;
    {
        std::vector<ParameterCase<std::unique_ptr<int>>> cases;
        cases.emplace_back("owned", std::make_unique<int>(42));
        std::vector<std::string> trace;
        FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace); };
        FixtureParameterBody<std::unique_ptr<int>> body = [](Context& context, Fixture&, const std::unique_ptr<int>& value) {
            context.check(value && *value == 42, "owned parameter");
        };
        CX_REQUIRE(add_scoped_parameterized<std::unique_ptr<int>>(registry, "suite", "test", std::move(cases), factory, body));
        // The factory is retained by the registry, so keep its referenced log alive during execution.
        auto result = run(registry);
        CX_CHECK(result.ok());
        CX_CHECK(result.passed == 1);
    }
}
CX_TEST("fixture_hooks", "teardown failure remains visible after body skip") {
    std::vector<std::string> trace;
    Registry registry;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("skip", 1);
    FixtureFactory factory = [&] { return std::make_unique<TraceFixture>(trace, false, true); };
    FixtureParameterBody<int> body = [&](Context& context, Fixture&, const int&) {
        trace.push_back("body");
        context.skip("not applicable");
        trace.push_back("unreachable");
    };
    CX_REQUIRE(add_scoped_parameterized<int>(registry, "suite", "test", std::move(cases), factory, body));
    const auto result = run(registry);
    CX_REQUIRE(result.tests.size() == 1);
    CX_CHECK(result.failed == 1 && result.skipped == 0);
    const auto& test = result.tests.front();
    CX_CHECK(test.status == Status::failed);
    CX_REQUIRE(test.events.size() == 2);
    CX_CHECK(test.events[0].kind == EventKind::skip && test.events[0].message == "not applicable");
    CX_CHECK(test.events[1].kind == EventKind::assertion && !test.events[1].passed);
    CX_CHECK(test.events[1].message == "fixture teardown threw: cleanup failed");
    CX_CHECK(trace == std::vector<std::string>({"construct", "setup", "body", "teardown", "destroy"}));
}
} // namespace
