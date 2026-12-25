// SPDX-License-Identifier: Apache-2.0
#include <cx/test/report.hpp>

#include <cassert>
#include <string>

int main() {
    using namespace cx::test;
    RunResult run{};
    run.selected = 3;
    run.repeat = 1;
    run.passed = 1;
    run.failed = 1;
    run.skipped = 1;
    run.elapsed_ns = 1234567890;

    TestResult passed{};
    passed.info.suite = "suite<&";
    passed.info.name = "pass\"";
    passed.status = Status::passed;
    passed.elapsed_ns = 123456789;
    passed.setup_completed = true;
    passed.body_started = true;
    passed.teardown_started = true;
    passed.teardown_completed = true;
    run.tests.push_back(passed);

    TestResult failed = passed;
    failed.info.name = "fail";
    failed.status = Status::failed;
    Event assertion{};
    assertion.kind = EventKind::assertion;
    assertion.phase = Phase::body;
    assertion.source.file = "test.cpp";
    assertion.source.line = 42;
    assertion.expression = "a < b";
    assertion.message = "bad \"value\" & more\n";
    assertion.passed = false;
    assertion.fatal = true;
    failed.events.push_back(assertion);
    run.tests.push_back(failed);

    TestResult skipped = passed;
    skipped.info.name = "skip";
    skipped.status = Status::skipped;
    Event skip{};
    skip.kind = EventKind::skip;
    skip.phase = Phase::setup;
    skip.message = "unavailable";
    skipped.events.push_back(skip);
    run.tests.push_back(skipped);

    RegistrationIssue issue{};
    issue.info.name = "duplicate";
    issue.message = "duplicate <name>";
    run.registration_issues.push_back(issue);
    run.error = "selection error";

    const auto json = format_report(run, ReportFormat::json);
    assert(json.front() == '{' && json.back() == '}');
    assert(json.find("\"status\":\"passed\"") < json.find("\"status\":\"failed\""));
    assert(json.find("\"status\":\"failed\"") < json.find("\"status\":\"skipped\""));
    assert(json.find("\"name\":\"pass\\\"\"") != std::string::npos);
    assert(json.find("bad \\\"value\\\" & more\\u000a") != std::string::npos);
    assert(json.find("\"line\":42") != std::string::npos);
    assert(json.find("\"registration_issues\":[{\"info\":") != std::string::npos);
    assert(json.find("\"error\":\"selection error\"") != std::string::npos);

    const auto xml = format_report(run, ReportFormat::junit);
    assert(xml.find("tests=\"5\" failures=\"1\" skipped=\"1\" errors=\"2\"") != std::string::npos);
    assert(xml.find("classname=\"suite&lt;&amp;\"") != std::string::npos);
    assert(xml.find("name=\"pass&quot;\"") != std::string::npos);
    assert(xml.find("<failure message=") != std::string::npos);
    assert(xml.find("<skipped message=") != std::string::npos);
    assert(xml.find("duplicate &lt;name&gt;") != std::string::npos);
    assert(xml.find("time=\"1.234567890\"") != std::string::npos);
    assert(xml.find("name=\"pass&quot;\" time=\"0.123456789\"") != std::string::npos);

    RunResult bytes{};
    TestResult unusual{};
    unusual.info.name = std::string("x\0\xFF\xC0\xAF", 5) + "\xE2\x82\xAC";
    unusual.status = Status::passed;
    bytes.tests.push_back(unusual);
    const std::string replacement = "\xEF\xBF\xBD";
    const auto encoded = format_report(bytes, ReportFormat::json);
    assert(encoded.find("x\\u0000" + replacement + replacement + replacement + "\xE2\x82\xAC") != std::string::npos);
    const auto sanitized = format_report(bytes, ReportFormat::junit);
    assert(sanitized.find("x" + replacement + replacement + replacement + replacement + "\xE2\x82\xAC") != std::string::npos);
    assert(sanitized.find('\0') == std::string::npos);

    const auto human = format_report(run, ReportFormat::human);
    assert(human.find("1 passed, 1 failed, 1 skipped") != std::string::npos);
    assert(human.find("duplicate <name>") != std::string::npos);
}
