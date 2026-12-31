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

const Registrar junit_registration_names("junit_report", "registration name collisions", [](Context& ctx) {
    RunResult run;
    auto add = [&](std::string suite, std::string name, std::string id = {}) {
        RegistrationIssue issue;
        issue.info.suite = suite;
        issue.info.name = name;
        issue.info.id = id;
        run.registration_issues.push_back(issue);
    };
    add("S", "T", "S/T");
    add("A.B", "C");
    add("A", "B.C");
    add("S", "T", "S/T");
    add("A", "B");
    add("A", "B");
    add("X", "value\x01");
    add("X", "value\x02");
    const auto xml = format_junit_report(run);
    const auto named = [&](const std::string& name) {
        return xml.find(" name=\"" + name + "\"") != std::string::npos;
    };
    ctx.check(named("S/T#registration1") && named("S/T#registration2"),
              "explicit IDs retain local ordinals");
    ctx.check(named("A.B/C#registration1") && named("A/B.C#registration1"),
              "distinct IDs with the same dotted label remain distinct");
    ctx.check(named("A/B#registration1") && named("A/B#registration2"),
              "repeated declarations without IDs use canonical ordinals");
    ctx.check(named("X/value%01#registration1") && named("X/value%02#registration1"),
              "lossy XML replacement cannot merge registration names");
});

const Registrar junit_fixture_lifecycle("junit_report", "actual fixture capture and cleanup", [](Context& ctx) {
    struct ReportFixture final : Fixture {
        void set_up(Context& context) override {
            context.check(true, "passing setup only");
            std::cout << "setup<&";
        }
        void body(Context& context) override {
            std::cerr << "body>";
            context.check(false, "body check", {"body.cpp", "body", 8, 0}, "actual <failure>");
        }
        void tear_down(Context& context) override {
            std::cout << "cleanup";
            context.check(false, "cleanup check", {"cleanup.cpp", "cleanup", 19, 0},
                          "cleanup & failure");
        }
    };

    Registry local;
    TestInfo info{"fixture", "owned output", stable_id("fixture", "owned output"),
                  SourceLocation::current(), {}};
    ctx.require(local.add(TestCase{std::move(info),
                    [] { return std::make_unique<ReportFixture>(); }}), "register fixture");
    RunOptions options;
    options.capture_output = true;
    const auto result = run(local, options);
    ctx.require(result.tests.size() == 1 && result.failed == 1, "real failed invocation");
    const auto xml = format_junit_report(result);
    ctx.check(xml.find("<testsuites tests=\"1\" failures=\"1\" skipped=\"0\"") != std::string::npos,
              "one failure per invocation, not per event");
    ctx.check(xml.find("<failure message=\"actual &lt;failure&gt;\">") != std::string::npos,
              "first actual failure message");
    ctx.check(xml.find("body.cpp:8: actual &lt;failure&gt;") != std::string::npos,
              "body failure location and escaped detail");
    ctx.check(xml.find("cleanup.cpp:19: cleanup &amp; failure") != std::string::npos,
              "teardown failure retained and escaped");
    ctx.check(xml.find("passing setup only") == std::string::npos,
              "passed assertions do not become JUnit failure details");
    ctx.check(xml.find("<system-out>setup&lt;&amp;cleanup</system-out>") != std::string::npos,
              "stdout includes setup and teardown");
    ctx.check(xml.find("<system-err>body&gt;</system-err>") != std::string::npos,
              "stderr remains distinct");
});

const Registrar junit_repeat_capture("junit_report", "actual repeated case capture", [](Context& ctx) {
    Registry local;
    unsigned calls = 0;
    ctx.require(local.add_function("repeat", "case", [&](Context& detail) {
        if (++calls == 1) {
            std::cout << "first";
            detail.skip("ordinary <skip>");
        }
        std::cout << "second";
        std::cerr << "retained";
    }), "register repeated case");
    RunOptions options;
    options.capture_output = true;
    options.repeat = 2;
    const auto result = run(local, options);
    ctx.require(calls == 2 && result.tests.size() == 2 && result.passed == 1 &&
                result.skipped == 1 && result.failed == 0, "actual repeat outcomes");
    const auto xml = format_junit_report(result);
    ctx.check(xml.find("<testsuites tests=\"2\" failures=\"0\" skipped=\"1\"") != std::string::npos,
              "one testcase per invocation");
    const auto skipped = xml.find("<skipped message=\"ordinary &lt;skip&gt;\"/>");
    const auto first = xml.find("<system-out>first</system-out>");
    const auto second = xml.find("<system-out>second</system-out><system-err>retained</system-err>");
    ctx.check(skipped != std::string::npos && first != std::string::npos &&
              second != std::string::npos && skipped < first && first < second,
              "skip reason and each captured output belong to their own invocation");
    ctx.check(xml.find("<failure") == std::string::npos, "skip is not failure");
});

} // namespace

int main(int argc, char** argv) { return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr); }
