// SPDX-License-Identifier: Apache-2.0
#include <cx/test/report.hpp>
#include <cassert>
#include <stop_token>
#include <string>

int main() {
    using namespace cx::test;
    Registry registry;
    std::stop_source stop;
    int calls = 0;
    assert(registry.add_function("suite", "a", [&](Context&) {
        ++calls;
        stop.request_stop();
    }));
    assert(registry.add_function("suite", "b", [&](Context&) { ++calls; }));
    RunOptions options;
    options.stop = stop.get_token();
    auto result = Runner{}.run(registry, options);
    assert(calls == 1 && result.cancelled && result.exit_code() == 2);
    assert(result.tests.size() == 1 && result.passed == 1 && result.failed == 0);
    auto xml = format_report(result, ReportFormat::junit);
    assert(xml.find("tests=\"2\" failures=\"0\" skipped=\"0\" errors=\"1\"") != std::string::npos);
    assert(xml.find("name=\"cancelled\"><error message=\"Run cancelled\">Run cancelled</error>") != std::string::npos);
    assert(xml.find("name=\"b\"") == std::string::npos);
    const auto human = format_report(result, ReportFormat::human);
    assert(human.find("Run cancelled\n") != std::string::npos);
    assert(human.find("1 passed, 0 failed, 0 skipped") != std::string::npos);
    // A cancelled report may not carry the runner's canonical error text.
    result.error.clear();
    const auto cancellation_only = format_report(result, ReportFormat::junit);
    assert(cancellation_only.find("tests=\"2\" failures=\"0\" skipped=\"0\" errors=\"1\"") != std::string::npos);
    assert(cancellation_only.find("name=\"cancelled\"") != std::string::npos);
    result.error = "other error";
    xml = format_report(result, ReportFormat::junit);
    assert(xml.find("tests=\"3\" failures=\"0\" skipped=\"0\" errors=\"2\"") != std::string::npos);
    assert(xml.find("name=\"run\"><error message=\"other error\"") != std::string::npos);

    const auto completed = Runner{}.run(registry);
    assert(completed.ok() && completed.passed == 2);
    auto success = format_report(completed, ReportFormat::junit);
    assert(success.find("tests=\"2\" failures=\"0\" skipped=\"0\" errors=\"0\"") != std::string::npos);
    assert(success.find("name=\"cancelled\"") == std::string::npos);
    assert(format_report(completed, ReportFormat::human).find("Run cancelled") == std::string::npos);
}
