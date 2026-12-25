// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/junit_report.hpp>
#include <cx/test/tap_report.hpp>
#include <cassert>
#include <stop_token>
#include <string>

using namespace cx::test;

int main() {
    Registry registry;
    std::stop_source stop;
    assert(registry.add_function("Suite","a",[&](Context&) { stop.request_stop(); }));
    assert(registry.add_function("Suite","b",[](Context&) { assert(false); }));
    RunOptions options;
    options.stop = stop.get_token();
    auto result = Runner{}.run(registry, options);
    assert(result.cancelled && result.error == "test run cancelled");
    assert(result.passed == 1 && result.tests.size() == 1 && result.exit_code() == 2);

    auto xml = format_junit_report(result);
    auto tap = format_tap_report(result);
    assert(xml.find("<testsuites tests=\"2\" failures=\"1\" skipped=\"0\"") != std::string::npos);
    assert(xml.find("name=\"cancelled\"") != std::string::npos);
    assert(xml.find("name=\"run\"") == std::string::npos);
    assert(tap.starts_with("TAP version 13\n1..2\n"));
    assert(tap.find("not ok 2 - run cancelled") != std::string::npos);
    assert(tap.find("not ok 3") == std::string::npos);

    // An independent run error must not disappear just because the run is cancelled.
    result.error = "observer failed";
    xml = format_junit_report(result);
    tap = format_tap_report(result);
    assert(xml.find("<testsuites tests=\"3\" failures=\"2\"") != std::string::npos);
    assert(xml.find("observer failed") != std::string::npos);
    assert(tap.starts_with("TAP version 13\n1..3\n"));
    assert(tap.find("not ok 2 - run\n") != std::string::npos);
    assert(tap.find("not ok 3 - run cancelled") != std::string::npos);

    RunResult unrelated{};
    unrelated.error = "test run cancelled"; // no cancellation flag: standalone error
    xml = format_junit_report(unrelated);
    tap = format_tap_report(unrelated);
    assert(xml.find("<testsuites tests=\"1\" failures=\"1\"") != std::string::npos);
    assert(xml.find("name=\"run\"") != std::string::npos);
    assert(tap.starts_with("TAP version 13\n1..1\n"));
    assert(tap.find("not ok 1 - run\n") != std::string::npos);
}
