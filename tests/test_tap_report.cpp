// SPDX-License-Identifier: Apache-2.0
#include <cx/test/tap_report.hpp>
#include <cx/test/unit.hpp>

#include <string>

using namespace cx::test;

CX_TEST(TapReport, PassedFailedAndSkipped) {
    RunResult result;
    TestResult passed;
    passed.info.suite = "suite";
    passed.info.name = "pass";
    passed.elapsed_ns = 123;
    result.tests.push_back(passed);

    TestResult failed;
    failed.info.suite = "suite";
    failed.info.name = "fail";
    failed.repetition = 2;
    failed.status = Status::failed;
    Event assertion;
    assertion.source.file = "example.cpp";
    assertion.source.line = 42;
    assertion.expression = "x == y";
    assertion.message = "bad \"value\"\nnext";
    failed.events.push_back(assertion);
    result.tests.push_back(failed);

    TestResult skipped;
    skipped.info.suite = "suite";
    skipped.info.name = "skip";
    skipped.status = Status::skipped;
    Event skip_event;
    skip_event.kind = EventKind::skip;
    skip_event.message = "unavailable";
    skipped.events.push_back(skip_event);
    result.tests.push_back(skipped);

    const auto tap = format_tap_report(result);
    CX_CHECK(tap.starts_with("TAP version 13\n1..3\n"));
    CX_CHECK(tap.find("ok 1 - suite.pass [0]\n") != std::string::npos);
    CX_CHECK(tap.find("elapsed_ns: 123\n") != std::string::npos);
    CX_CHECK(tap.find("not ok 2 - suite.fail [2]\n") != std::string::npos);
    CX_CHECK(tap.find("file: \"example.cpp\"") != std::string::npos);
    CX_CHECK(tap.find("line: 42") != std::string::npos);
    CX_CHECK(tap.find("bad \\\"value\\\"\\u000Anext") != std::string::npos);
    CX_CHECK(tap.find("ok 3 - suite.skip [0] # SKIP unavailable\n") != std::string::npos);
}

CX_TEST(TapReport, EscapesAndBoundsDiagnostics) {
    RunResult result;
    TestResult failed;
    failed.info.name = "name # TODO\nnext\\end";
    failed.status = Status::failed;
    Event event;
    event.message = std::string(2000, 'x');
    event.expression = std::string(1, static_cast<char>(0xFF));
    for (int i = 0; i < 10; ++i) failed.events.push_back(event);
    result.tests.push_back(failed);
    const auto tap = format_tap_report(result);
    CX_CHECK(tap.find("not ok 1 - name \\x23 TODO\\x0Anext\\x5Cend [0]\n") != std::string::npos);
    CX_CHECK(tap.find("\\uFFFD") != std::string::npos);
    CX_CHECK(tap.find("...[truncated]") != std::string::npos);
    CX_CHECK(tap.find("omitted_events: 2") != std::string::npos);
    CX_CHECK(tap.find(std::string(1025, 'x')) == std::string::npos);
}

CX_TEST(TapReport, EmptyAndRunErrors) {
    RunResult empty;
    CX_CHECK(format_tap_report(empty) == "TAP version 13\n1..0 # SKIP No tests ran\n");

    RunResult result;
    RegistrationIssue issue;
    issue.message = "duplicate";
    result.registration_issues.push_back(issue);
    result.error = "selection failed";
    result.cancelled = true;
    const auto tap = format_tap_report(result);
    CX_CHECK(tap.starts_with("TAP version 13\n1..3\n"));
    CX_CHECK(tap.find("not ok 1 - registration\n") != std::string::npos);
    CX_CHECK(tap.find("not ok 2 - run\n") != std::string::npos);
    CX_CHECK(tap.find("not ok 3 - run cancelled\n") != std::string::npos);
}
