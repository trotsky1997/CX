// SPDX-License-Identifier: Apache-2.0
#include <cx/test/jsonl_report.hpp>
#include <cx/test/unit.hpp>

#include <stdexcept>
#include <string>
#include <string_view>

using namespace cx::test;

namespace {

std::string_view next_line(std::string_view& remaining) {
    const auto end = remaining.find('\n');
    if (end == std::string_view::npos) {
        CX_CHECK(false);
        remaining = {};
        return {};
    }
    const auto line = remaining.substr(0, end);
    remaining.remove_prefix(end + 1);
    return line;
}

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

} // namespace

CX_TEST("jsonl_report", "runner_results_and_order") {
    Registry registry;
    CX_REQUIRE(registry.add_function("jsonl", "pass", [](Context& ctx) {
        ctx.check(true, "true", {"pass.cpp", "pass", 11, 2});
        ctx.check(true, "second", {"pass.cpp", "pass", 12, 3});
    }));
    CX_REQUIRE(registry.add_function("jsonl", "fail", [](Context& ctx) {
        ctx.check(false, "a == b", {"fail.cpp", "fail", 21, 4}, "different");
        throw std::runtime_error("failure detail");
    }));
    CX_REQUIRE(registry.add_function("jsonl", "skip", [](Context& ctx) {
        ctx.skip("unavailable", {"skip.cpp", "skip", 31, 5});
    }));
    RunOptions options;
    options.repeat = 2;
    const auto result = run(registry, options);
    CX_REQUIRE(result.tests.size() == 6);
    const auto report = format_jsonl_report(result);
    std::string_view lines = report;
    for (std::size_t i = 0; i < result.tests.size(); ++i) {
        const auto& test = result.tests[i];
        const auto line = next_line(lines);
        const auto index = "\"test_index\":" + std::to_string(i);
        CX_CHECK(contains(line, "\"type\":\"test\""));
        CX_CHECK(contains(line, index));
        CX_CHECK(contains(line, "\"name\":\"" + test.info.name + "\""));
        CX_CHECK(contains(line, "\"repetition\":" + std::to_string(test.repetition)));
        const auto status = test.status == Status::passed ? "passed" :
                            test.status == Status::failed ? "failed" : "skipped";
        CX_CHECK(contains(line, std::string("\"status\":\"") + status + "\""));
        for (std::size_t j = 0; j < test.events.size(); ++j) {
            const auto event = next_line(lines);
            CX_CHECK(contains(event, "\"type\":\"event\""));
            CX_CHECK(contains(event, index));
            CX_CHECK(contains(event, "\"event_index\":" + std::to_string(j)));
            if (test.events[j].kind == EventKind::exception) {
                CX_CHECK(contains(event, "\"kind\":\"exception\""));
                CX_CHECK(contains(event, "failure detail"));
            } else if (test.events[j].kind == EventKind::skip) {
                CX_CHECK(contains(event, "\"kind\":\"skip\""));
                CX_CHECK(contains(event, "skip.cpp"));
                CX_CHECK(contains(event, "\"line\":31,\"column\":5"));
            } else {
                CX_CHECK(contains(event, "\"kind\":\"assertion\""));
            }
        }
    }
    const auto summary = next_line(lines);
    CX_CHECK(contains(summary, "\"type\":\"run\""));
    CX_CHECK(contains(summary, "\"passed\":2,\"failed\":2,\"skipped\":2"));
    CX_CHECK(contains(summary, "\"exit_code\":1"));
    CX_CHECK(lines.empty());
}

CX_TEST("jsonl_report", "escaping_and_captured_bytes") {
    RunResult result;
    TestResult test;
    test.info.suite = "suite\n\"";
    test.info.name = "name\\\t";
    test.info.id = "id";
    test.info.source = {"file\r", "function", 7, 9};
    test.info.tags = {"tag"};
    test.output = TestOutput{std::string("A\0\xFF\xC0\xAF", 5), "err\n", true, false};
    Event event;
    event.kind = EventKind::assertion;
    event.phase = Phase::teardown;
    event.source = {"event.cpp", "cleanup", 42, 3};
    event.expression = "x < y";
    event.message = "\"quoted\" \\ slash";
    event.fatal = true;
    test.events.push_back(event);
    result.tests.push_back(test);
    const auto report = format_jsonl_report(result);
    std::string_view lines = report;
    const auto record = next_line(lines);
    CX_CHECK(contains(record, "suite\\u000a\\\""));
    CX_CHECK(contains(record, "name\\\\\\u0009"));
    CX_CHECK(contains(record, "file\\u000d"));
    CX_CHECK(contains(record, "A\\u0000\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"));
    CX_CHECK(contains(record, "\"stdout_bytes\":[65,0,255,192,175]"));
    CX_CHECK(contains(record, "\"stderr_bytes\":[101,114,114,10]"));
    CX_CHECK(contains(record, "\"stdout_truncated\":true,\"stderr_truncated\":false"));
    const auto detail = next_line(lines);
    CX_CHECK(contains(detail, "\"phase\":\"teardown\""));
    CX_CHECK(contains(detail, "\"source\":{\"file\":\"event.cpp\",\"function\":\"cleanup\",\"line\":42,\"column\":3}"));
    CX_CHECK(contains(detail, "\"passed\":false,\"fatal\":true"));
    CX_CHECK(contains(next_line(lines), "\"type\":\"run\""));
    CX_CHECK(lines.empty());
}

CX_TEST("jsonl_report", "unicode_and_malformed_sequences") {
    RunResult result;
    result.error = std::string("\xE2\x82\xAC\xF0\x9F\x98\x80") +
                   std::string("\xED\xA0\x80\xE2\x82", 5);
    const auto report = format_jsonl_report(result);
    const std::string replacement = "\xEF\xBF\xBD";
    CX_CHECK(contains(report, std::string("\xE2\x82\xAC\xF0\x9F\x98\x80") +
                              replacement + replacement + replacement + replacement + replacement));
    CX_CHECK(contains(report, "\"ok\":false,\"exit_code\":2"));
}

CX_TEST("jsonl_report", "registration_issues_and_ownership") {
    std::string report;
    {
        Registry registry;
        CX_REQUIRE(registry.add_function("dup", "case", [](Context&) {}, {"first.cpp", "first", 1, 0}));
        registry.add_function("dup", "case", [](Context&) {}, {"second.cpp", "second", 2, 0});
        const auto result = run(registry);
        CX_REQUIRE(!result.registration_issues.empty());
        report = format_jsonl_report(result);
    }
    CX_CHECK(contains(report, "\"type\":\"registration_issue\""));
    CX_CHECK(contains(report, "first.cpp"));
    CX_CHECK(contains(report, "second.cpp"));
    CX_CHECK(contains(report, "\"exit_code\":2"));
}

CX_TEST("jsonl_report", "empty_run_and_zero_seed") {
    RunResult result;
    result.seed = 0;
    const auto report = format_jsonl_report(result);
    std::string_view lines = report;
    const auto summary = next_line(lines);
    CX_CHECK(contains(summary, "\"type\":\"run\""));
    CX_CHECK(contains(summary, "\"seed\":0"));
    CX_CHECK(contains(summary, "\"ok\":true,\"exit_code\":0"));
    CX_CHECK(lines.empty());
}

CX_TEST("jsonl_report", "cancelled_run_completed_prefix") {
    Registry registry;
    std::stop_source stop;
    int called = 0;
    CX_REQUIRE(registry.add_function("cancel", "a-first", [&](Context& ctx) {
        ++called;
        ctx.check(true, "completed check");
        stop.request_stop();
    }));
    CX_REQUIRE(registry.add_function("cancel", "b-second", [&](Context&) {
        ++called;
    }));
    RunOptions options;
    options.repeat = 2;
    options.stop = stop.get_token();
    const auto run_result = run(registry, options);
    CX_REQUIRE(run_result.tests.size() == 1);
    CX_CHECK(called == 1 && run_result.selected == 2 && run_result.repeat == 2);
    CX_CHECK(run_result.cancelled && run_result.passed == 1 && run_result.exit_code() == 2);
    const auto report = format_jsonl_report(run_result);
    std::string_view lines = report;
    const auto test_line = next_line(lines);
    CX_CHECK(contains(test_line, "\"type\":\"test\""));
    CX_CHECK(contains(test_line, "\"name\":\"a-first\""));
    CX_CHECK(contains(test_line, "\"test_index\":0"));
    CX_CHECK(contains(test_line, "\"repetition\":0"));
    CX_CHECK(contains(test_line, "\"status\":\"passed\""));
    const auto event_line = next_line(lines);
    CX_CHECK(contains(event_line, "\"type\":\"event\""));
    CX_CHECK(contains(event_line, "\"test_index\":0"));
    CX_CHECK(contains(event_line, "\"event_index\":0"));
    CX_CHECK(contains(event_line, "\"expression\":\"completed check\""));
    const auto summary_line = next_line(lines);
    CX_CHECK(contains(summary_line, "\"type\":\"run\""));
    CX_CHECK(contains(summary_line, "\"selected\":2,\"repeat\":2"));
    CX_CHECK(contains(summary_line, "\"passed\":1,\"failed\":0,\"skipped\":0"));
    CX_CHECK(contains(summary_line, "\"cancelled\":true,\"ok\":false,\"exit_code\":2"));
    CX_CHECK(contains(summary_line, "\"error\":\"test run cancelled\""));
    CX_CHECK(lines.empty());

    // An already stopped run has no synthetic test/event records.
    const auto pre_cancelled = run(registry, options);
    CX_CHECK(called == 1 && pre_cancelled.tests.empty());
    const auto empty_report = format_jsonl_report(pre_cancelled);
    lines = empty_report;
    const auto empty_summary = next_line(lines);
    CX_CHECK(contains(empty_summary, "\"type\":\"run\""));
    CX_CHECK(contains(empty_summary, "\"selected\":0,\"repeat\":2"));
    CX_CHECK(contains(empty_summary, "\"passed\":0,\"failed\":0,\"skipped\":0"));
    CX_CHECK(contains(empty_summary, "\"cancelled\":true,\"ok\":false,\"exit_code\":2"));
    CX_CHECK(lines.empty());
}
