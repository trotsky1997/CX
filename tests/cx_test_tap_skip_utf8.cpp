// SPDX-License-Identifier: Apache-2.0
#include <cx/test/tap_report.hpp>
#include <cassert>
#include <string>

using namespace cx::test;

namespace {
std::string point(std::string reason) {
    RunResult result;
    TestResult test;
    test.info.name = "case";
    test.status = Status::skipped;
    Event event;
    event.kind = EventKind::skip;
    event.message = std::move(reason);
    test.events.push_back(std::move(event));
    result.tests.push_back(std::move(test));
    const auto report = format_tap_report(result);
    const std::string prefix = "TAP version 13\n1..1\nok 1 - case [0] # SKIP ";
    assert(report.starts_with(prefix));
    return report.substr(prefix.size(), report.find('\n', prefix.size()) - prefix.size());
}
void failure_diagnostic_boundary() {
    RunResult result;
    TestResult test;
    test.info.name = "failure";
    test.status = Status::failed;
    const std::string euro = "\xe2\x82\xac";
    for (int i=0; i<9; ++i) {
        Event passed;
        passed.passed = true;
        passed.message = "not a failure";
        test.events.push_back(passed);
        Event failed;
        failed.expression = "failure-" + std::to_string(i);
        if (i == 0)
            failed.message = std::string(1022, 'x') + euro;
        else if (i == 1)
            failed.message = std::string(1021, 'y') + euro;
        else if (i == 2)
            failed.message = euro + std::string(1, char(0xff)) + "\n";
        test.events.push_back(failed);
    }
    result.tests.push_back(std::move(test));
    const auto report = format_tap_report(result);
    assert(report.starts_with("TAP version 13\n1..1\nnot ok 1 - failure [0]\n"));
    assert(report.find("message: \"" + std::string(1022, 'x') + "...[truncated]\"\n") != std::string::npos);
    assert(report.find("message: \"" + std::string(1021, 'y') + "\\u20AC\"\n") != std::string::npos);
    assert(report.find("message: \"\\u20AC\\uFFFD\\u000A\"\n") != std::string::npos);
    for (int i=0; i<8; ++i)
        assert(report.find("expression: \"failure-" + std::to_string(i) + "\"") != std::string::npos);
    assert(report.find("failure-8") == std::string::npos);
    assert(report.find("not a failure") == std::string::npos);
    assert(report.find("omitted_events: 1\n") != std::string::npos);
}
}
int main() {
    failure_diagnostic_boundary();
    const std::string euro = "\xe2\x82\xac";
    assert(point(std::string(1023, 'x') + euro + "tail") ==
           std::string(1023, 'x') + "...[truncated]");
    assert(point(std::string(1021, 'x') + euro + "tail") ==
           std::string(1021, 'x') + euro + "...[truncated]");
    // Exactly fits: retain the whole scalar, no marker.
    assert(point(std::string(1021, 'x') + euro) == std::string(1021, 'x') + euro);
    assert(point(std::string(1, char(0xff)) + "#\n") == "\\uFFFD\\x23\\x0A");
}
