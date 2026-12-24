// SPDX-License-Identifier: Apache-2.0
#include <cx/test/junit_report.hpp>
#include <cx/test/runner_main.hpp>
#include <iostream>

#include <string>

namespace {
using namespace cx::test;

const Registrar junit_empty("junit_report", "empty run", [](Context& ctx) {
    const auto xml = format_junit_report(RunResult{});
    ctx.check(xml.find("<testsuites tests=\"0\" failures=\"0\" skipped=\"0\"") != std::string::npos,
              "empty counts");
    ctx.check(xml.find("</testsuites>") != std::string::npos, "root closed");
});

const Registrar junit_cases("junit_report", "statuses and durations", [](Context& ctx) {
    RunResult run;
    TestResult pass;
    pass.info.suite = "Alpha";
    pass.info.name = "pass";
    pass.elapsed_ns = 1234567890;
    run.tests.push_back(pass);
    TestResult fail;
    fail.info.suite = "Beta";
    fail.info.name = "fail";
    fail.status = Status::failed;
    Event assertion;
    assertion.message = "expected < 4 & got 5";
    assertion.source.file = "file.cpp";
    assertion.source.line = 12;
    fail.events.push_back(assertion);
    Event exception;
    exception.kind = EventKind::exception;
    exception.message = "second failure";
    fail.events.push_back(exception);
    run.tests.push_back(fail);
    TestResult skip;
    skip.info.suite = "Alpha";
    skip.info.name = "skip";
    skip.status = Status::skipped;
    Event reason;
    reason.kind = EventKind::skip;
    reason.message = "unavailable";
    skip.events.push_back(reason);
    run.tests.push_back(skip);
    run.elapsed_ns = 2000000000;
    const auto xml = format_junit_report(run);
    ctx.check(xml.find("tests=\"3\" failures=\"1\" skipped=\"1\"") != std::string::npos,
              "counts from cases");
    ctx.check(xml.find("time=\"1.23456789\"") != std::string::npos, "duration in seconds");
    ctx.check(xml.find("time=\"2\"") != std::string::npos, "run duration");
    ctx.check(xml.find("<failure message=\"expected &lt; 4 &amp; got 5\">file.cpp:12: ") != std::string::npos,
              "failure message and location");
    ctx.check(xml.find("second failure") != std::string::npos, "all failures retained");
    ctx.check(xml.find("<skipped message=\"unavailable\"/>") != std::string::npos, "skip reason");
    const auto alpha = xml.find("<testsuite name=\"Alpha\"");
    const auto skipped = xml.find("name=\"skip\"");
    const auto beta = xml.find("<testsuite name=\"Beta\"");
    ctx.check(alpha < skipped && skipped < beta, "first-seen suite order");
    ctx.check(xml == format_junit_report(run), "deterministic serialization");
});

const Registrar junit_escape("junit_report", "XML escaping", [](Context& ctx) {
    RunResult run;
    TestResult test;
    test.info.suite = "A&\"'<>";
    test.info.name = "line\n\t\r";
    test.output = TestOutput{};
    test.output->stdout_bytes = std::string("x\0", 2) + "\xC0\xAF";
    test.output->stderr_bytes = "\xE2\x82\xAC";
    run.tests.push_back(test);
    const auto xml = format_junit_report(run);
    ctx.check(xml.find("A&amp;&quot;&apos;&lt;&gt;") != std::string::npos, "attribute escaping");
    ctx.check(xml.find("line&#10;&#9;&#13;") != std::string::npos, "whitespace escaping");
    ctx.check(xml.find("<system-out>x\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD</system-out>") != std::string::npos,
              "invalid XML and UTF-8 replaced individually");
    ctx.check(xml.find("<system-err>\xE2\x82\xAC</system-err>") != std::string::npos, "Unicode preserved");
});

const Registrar junit_run_errors("junit_report", "run failures", [](Context& ctx) {
    RunResult run;
    run.error = "selection failed";
    run.cancelled = true;
    RegistrationIssue issue;
    issue.info.suite = "S";
    issue.info.name = "T";
    issue.message = "duplicate";
    run.registration_issues.push_back(issue);
    const auto xml = format_junit_report(run);
    ctx.check(xml.find("tests=\"3\" failures=\"3\" skipped=\"0\"") != std::string::npos, "run failure counts");
    ctx.check(xml.find("name=\"S.T\"") != std::string::npos, "registration issue included");
    ctx.check(xml.find("selection failed") != std::string::npos, "run error included");
    ctx.check(xml.find("Run cancelled") != std::string::npos, "cancellation included");
});

} // namespace

int main(int argc, char** argv) { return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr); }
