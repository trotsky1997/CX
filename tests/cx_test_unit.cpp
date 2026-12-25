// SPDX-License-Identifier: Apache-2.0
#include "cx/test/unit.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx::test;
void expect(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const TestResult& only(const RunResult& result) {
    expect(result.tests.size() == 1, "one actual test result required"); return result.tests.front();
}
bool predicate_exception() { throw std::runtime_error("predicate failure"); }
struct Lifecycle final : Fixture {
    std::vector<std::string>& trace;
    std::string mode;
    int value = 0;
    Lifecycle(std::vector<std::string>& events, std::string selected) : trace(events), mode(std::move(selected)) { trace.push_back("construct"); }
    ~Lifecycle() override { trace.push_back("destroy"); }
    void set_up(Context& context) override {
        trace.push_back("setup"); value = 41;
        if (mode == "setup-fatal") context.require(false, "setup precondition");
        if (mode == "setup-exception") throw std::runtime_error("setup threw");
        if (mode == "setup-skip") context.skip("setup unavailable");
    }
    void body(Context& context) override {
        trace.push_back("body"); context.check(value == 41, "fresh fixture value"); ++value;
        if (mode == "body-fatal") context.require(false, "fatal body");
        if (mode == "body-exception") throw std::runtime_error("body threw");
        if (mode == "double-exception") throw std::runtime_error("first body failure");
        if (mode == "fail-then-skip") context.check(false, "prior failure");
        if (mode == "body-skip" || mode == "fail-then-skip" || mode == "skip-teardown-failure") context.skip("body skipped");
        trace.push_back("body-end");
    }
    void tear_down(Context& context) override {
        trace.push_back("teardown");
        if (mode == "double-exception") throw std::runtime_error("second teardown failure");
        if (mode == "skip-teardown-failure") context.require(false, "cleanup failure");
    }
};
void add_lifecycle(Registry& registry, std::vector<std::string>& trace, std::string mode) {
    registry.add({{"lifecycle", mode, {}, SourceLocation::current(), {}},
        [&trace, mode = std::move(mode)] { return std::make_unique<Lifecycle>(trace, mode); }});
}
void identities_and_registration_errors() {
    expect(stable_id("suite/path", "a %") == "suite%2Fpath/a%20%25", "ids escape the actual suite/name bytes without a hash");
    expect(stable_id("a/b", "c") != stable_id("a", "b/c"), "suite/name delimiter cannot collide with a name byte");
    Registry registry;
    int executions = 0;
    registry.add_function("z", "last", [&](Context&) { ++executions; });
    registry.add_function("a", "second", [&](Context&) { ++executions; });
    registry.add_function("a", "first", [&](Context&) { ++executions; }, {}, {"fast", "local"});
    const auto list = registry.list();
    expect(list.size() == 3 && list[0].id == "a/first" && list[1].id == "a/second" && list[2].id == "z/last", "listing uses stable declaration identities rather than registration order");
    expect(list[0].tags == std::vector<std::string>({"fast", "local"}), "registered tags remain explicit metadata");
    const SourceLocation early{"a.cpp", "register-a", 2, 0}, late{"z.cpp", "register-z", 9, 0};
    Registry left, right;
    left.add_function("duplicate", "case", [&](Context&) { ++executions; }, late);
    expect(!left.add_function("duplicate", "case", [&](Context&) { ++executions; }, early), "duplicate registration is recorded rather than thrown from a static initializer");
    right.add_function("duplicate", "case", [&](Context&) { ++executions; }, early);
    right.add_function("duplicate", "case", [&](Context&) { ++executions; }, late);
    expect(left.issues().size() == 1 && right.issues().size() == 1, "duplicate issue exists");
    expect(left.issues()[0].info.source.file == right.issues()[0].info.source.file &&
        left.issues()[0].previous_source.file == right.issues()[0].previous_source.file,
        "duplicate source records do not depend on registration order");
    const auto blocked = run(left);
    expect(blocked.exit_code() == 2 && blocked.tests.empty() && executions == 0, "ambiguous registrations do not execute any body");
    Registry invalid;
    expect(!invalid.add_function("", "empty suite", [](Context&) {}), "empty suite is an explicit registration issue");
    expect(!invalid.add_function("invalid", "missing body", TestFunction{}), "missing body is not deferred into an empty invocation");
    expect(run(invalid).registration_issues.size() == 2, "all invalid registration issues survive reporting");
}
void assertions_single_evaluation_and_source() {
    Registry registry;
    int evaluations = 0, after_check = 0, after_require = 0;
    std::uint32_t failure_line = 0;
    registry.add_function("assertion", "nonfatal", [&](Context& context) {
        CX_CHECK(++evaluations == 1);
        failure_line = __LINE__ + 1;
        CX_CHECK(false);
        ++after_check;
        CX_CHECK(predicate_exception());
        ++after_check;
        context.check(true, "direct explicit context");
    });
    auto result = run(registry);
    const auto& test = only(result);
    expect(result.failed == 1 && result.exit_code() == 1 && evaluations == 1 && after_check == 2, "CHECK evaluates once, records failure and continues after false/throwing predicates");
    expect(test.events.size() == 4 && test.events[0].passed && !test.events[1].passed, "actual successful and failed assertion events are retained");
    expect(test.events[1].source.line == failure_line && test.events[1].source.file.ends_with("cx_test_unit.cpp"), "assertion location is the actual macro call site");
    expect(test.events[2].kind == EventKind::assertion && test.events[2].message.find("predicate failure") != std::string::npos && !test.events[2].fatal,
        "a throwing CHECK predicate is a sourced nonfatal assertion event");
    Registry fatal;
    fatal.add_function("assertion", "fatal", [&](Context&) { CX_REQUIRE(false); ++after_require; });
    result = run(fatal);
    expect(only(result).status == Status::failed && only(result).events[0].fatal && !only(result).body_completed && after_require == 0,
        "REQUIRE ends the active body through the runner control boundary");
    expect(!active_context(), "completed assertions leave no active test context");
    bool outside = false;
    try { (void)current_context(); } catch (const std::logic_error&) { outside = true; }
    expect(outside, "assertions outside a test never silently pass");
}
void fresh_fixtures_and_phase_lifetimes() {
    std::vector<std::string> trace;
    Registry normal; add_lifecycle(normal, trace, "normal");
    RunOptions options; options.repeat = 2;
    const auto repeated = run(normal, options);
    expect(repeated.passed == 2 && repeated.tests.size() == 2 && repeated.tests[0].info.id == repeated.tests[1].info.id &&
        repeated.tests[0].repetition == 0 && repeated.tests[1].repetition == 1, "repetition creates actual separate runs with one stable id");
    const std::vector<std::string> once{"construct","setup","body","body-end","teardown","destroy"};
    auto twice = once; twice.insert(twice.end(), once.begin(), once.end());
    expect(trace == twice, "each repetition constructs and destroys its own fixture");
    expect(repeated.tests[0].setup_completed && repeated.tests[0].body_completed && repeated.tests[0].teardown_completed,
        "successful lifecycle flags describe actual completed phases");
    for (const auto* mode : {"setup-fatal", "setup-exception", "setup-skip"}) {
        trace.clear(); Registry registry; add_lifecycle(registry, trace, mode);
        const auto result = run(registry); const auto& test = only(result);
        expect(trace == std::vector<std::string>({"construct","setup","teardown","destroy"}), "a setup interruption suppresses body but still tears down the constructed fixture");
        expect(test.setup_started && !test.setup_completed && !test.body_started && test.teardown_completed,
            "setup interruption lifecycle is explicit");
        expect(test.status == (std::string_view(mode) == "setup-skip" ? Status::skipped : Status::failed), "skip and failed setup have distinct statuses");
    }
    trace.clear(); Registry body; add_lifecycle(body, trace, "body-fatal");
    const auto aborted = run(body);
    expect(only(aborted).body_started && !only(aborted).body_completed && only(aborted).teardown_completed,
        "fatal body assertion still runs teardown");
    expect(trace.back() == "destroy" && std::find(trace.begin(), trace.end(), "body-end") == trace.end(), "fatal control does not execute the remainder of body");
}
void skip_failure_precedence_and_exception_positions() {
    for (const auto* mode : {"body-skip", "fail-then-skip", "skip-teardown-failure"}) {
        std::vector<std::string> trace; Registry registry; add_lifecycle(registry, trace, mode);
        const auto result = run(registry); const auto& test = only(result);
        expect(test.status == (std::string_view(mode) == "body-skip" ? Status::skipped : Status::failed), "an actual failure cannot be erased by a skip");
        expect(std::any_of(test.events.begin(), test.events.end(), [](const Event& event) { return event.kind == EventKind::skip; }), "skip reason remains in the event sequence");
        expect(test.teardown_started && trace.back() == "destroy", "skip also releases the fixture");
    }
    std::vector<std::string> trace; Registry registry; add_lifecycle(registry, trace, "double-exception");
    const auto result = run(registry); const auto& test = only(result);
    expect(test.status == Status::failed && test.events.size() == 3, "assertion and both phase exceptions remain available");
    expect(test.events[1].phase == Phase::body && test.events[2].phase == Phase::teardown, "exceptions retain their actual lifecycle phases");
    for (std::size_t index = 1; index < test.events.size(); ++index)
        expect(test.events[index].kind == EventKind::exception && test.events[index].source.file.empty() &&
            test.events[index].source.line == 0 && test.events[index].source.column == 0,
            "an exception without coordinates has unknown location rather than a fabricated registration point");
    Registry constructor;
    constructor.add({{"construction","throws",{},SourceLocation::current(),{}}, []() -> std::unique_ptr<Fixture> { throw std::runtime_error("factory failed"); }});
    const auto failed = run(constructor);
    expect(only(failed).events[0].phase == Phase::construction && !only(failed).setup_started && !only(failed).teardown_started,
        "an unconstructed fixture does not receive setup or teardown");
    Registry null;
    null.add({{"construction","null",{},{},{}}, []() -> std::unique_ptr<Fixture> { return {}; }});
    expect(only(run(null)).status == Status::failed, "null fixture factory cannot produce a false passing result");
}
void filtering_order_fail_fast_and_nested_context() {
    Registry registry;
    std::vector<std::string> order;
    registry.add_function("b", "last", [&](Context&) { order.push_back("b"); });
    registry.add_function("a", "second", [&](Context&) { order.push_back("second"); }, {}, {"local"});
    registry.add_function("a", "first", [&](Context&) { order.push_back("first"); }, {}, {"local"});
    RunOptions options; options.repeat = 2;
    options.filter = [](const TestInfo& info) { return std::find(info.tags.begin(), info.tags.end(), "local") != info.tags.end(); };
    const auto selected = run(registry, options);
    expect(selected.selected == 2 && selected.passed == 4 && order == std::vector<std::string>({"first","second","first","second"}),
        "explicit filtering and per-round deterministic ordering affect actual execution");
    std::uint64_t case_intervals = 0;
    for (const auto& test : selected.tests) case_intervals += test.elapsed_ns;
    expect(case_intervals <= selected.elapsed_ns, "whole serial interval includes every completed fixture interval; zero resolution remains valid");
    options.filter = [](const TestInfo& info) { return info.id == stable_id("a", "second"); };
    expect(run(registry, options).tests.size() == 2, "stable ids are directly selectable");
    options.repeat = 0; expect(run(registry, options).exit_code() == 2, "zero repeat is a configuration error");
    options.repeat = 1; options.filter = [](const TestInfo&) -> bool { throw std::runtime_error("filter failure"); };
    const auto invalid = run(registry, options);
    expect(invalid.exit_code() == 2 && invalid.tests.empty(), "selection errors do not execute test bodies");
    Registry fail_fast; int later = 0;
    fail_fast.add_function("a", "bad", [](Context&) { CX_CHECK(false); });
    fail_fast.add_function("z", "later", [&](Context&) { ++later; });
    options = {}; options.fail_fast = true; options.repeat = 3;
    const auto stopped = run(fail_fast, options);
    expect(stopped.tests.size() == 1 && stopped.failed == 1 && later == 0, "fail-fast stops after one completed failed result");
    Registry outer;
    outer.add_function("nested", "outer", [](Context& context) {
        auto* previous = active_context();
        Registry inner; inner.add_function("nested", "inner", [](Context&) { CX_CHECK(true); });
        const auto result = run(inner);
        CX_CHECK(result.passed == 1);
        CX_CHECK(active_context() == previous && &current_context() == &context);
    });
    const auto nested = run(outer);
    expect(only(nested).events.size() == 2 && nested.passed == 1 && !active_context(), "nested runs restore the outer context without mixing events");
}
void registration_changes_only_affect_next_run() {
    Registry registry;
    int original_runs = 0;
    int late_runs = 0;
    expect(registry.add_function("snapshot", "original", [&](Context&) {
        ++original_runs;
        if (original_runs == 1)
            expect(registry.add_function("snapshot", "late", [&](Context&) { ++late_runs; }),
                   "late registration succeeds");
    }), "original registration succeeds");
    RunOptions options;
    options.repeat = 2;
    auto first = run(registry, options);
    expect(first.ok() && first.selected == 1 && first.passed == 2 &&
           original_runs == 2 && late_runs == 0,
           "late registration cannot enter current repeated snapshot");
    auto subsequent = run(registry);
    expect(subsequent.ok() && subsequent.selected == 2 && subsequent.passed == 2 &&
           original_runs == 3 && late_runs == 1,
           "subsequent explicit run observes the late case");
    expect(!registry.add_function("snapshot", "late", [&](Context&) { ++late_runs; }),
           "duplicate is rejected");
    auto rejected = run(registry);
    expect(rejected.exit_code() == 2 && rejected.tests.empty() &&
           rejected.registration_issues.size() == 1 && original_runs == 3 && late_runs == 1,
           "duplicate registry issue blocks future execution");
}
struct MacroFixture : Fixture {
    int value = 0;
    void set_up(Context&) override { value = 42; }
};
CX_TEST("macro", "function") { int evaluations = 0; CX_REQUIRE(++evaluations == 1); CX_CHECK(evaluations == 1); }
CX_TEST_F(MacroFixture, "macro", "fixture") { CX_CHECK(value == 42); value = 0; }
}

int main() {
    try {
        identities_and_registration_errors(); assertions_single_evaluation_and_source();
        fresh_fixtures_and_phase_lifetimes(); skip_failure_precedence_and_exception_positions();
        filtering_order_fail_fast_and_nested_context();
        registration_changes_only_affect_next_run();
        cx::test::RunOptions options; options.repeat = 2;
        options.filter = [](const cx::test::TestInfo& info) { return info.suite == "macro"; };
        const auto macros = cx::test::run(options);
        expect(macros.selected == 2 && macros.passed == 4, "public registration and fixture macros reach the same real runner");
        std::cout << "cx-test core units\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
