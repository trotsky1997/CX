// SPDX-License-Identifier: Apache-2.0
#include <cx/test/merge.hpp>
#include <cx/test/unit.hpp>

#include <limits>
#include <iostream>
#include <string>
#include <vector>

namespace {

cx::test::RunResult shard_result(std::string suite, std::string name,
                                 cx::test::Status status, std::size_t selected,
                                 std::size_t repeat, std::uint64_t elapsed) {
    using namespace cx::test;
    RunResult result;
    result.selected = selected;
    result.repeat = repeat;
    result.elapsed_ns = elapsed;
    TestResult test;
    test.info.suite = std::move(suite);
    test.info.name = std::move(name);
    test.info.id = stable_id(test.info.suite, test.info.name);
    test.status = status;
    test.elapsed_ns = elapsed;
    result.tests.push_back(std::move(test));
    switch (status) {
    case Status::passed: result.passed = 1; break;
    case Status::failed: result.failed = 1; break;
    case Status::skipped: result.skipped = 1; break;
    }
    return result;
}

} // namespace

CX_TEST("merge", "appends ordered shard results and preserves duplicate ids") {
    using namespace cx::test;
    auto first = shard_result("same", "case", Status::passed, 1, 1, 10);
    auto second = shard_result("same", "case", Status::failed, 1, 2, 20);
    auto merged = aggregate_runs({{"linux", std::move(first)}, {"windows", std::move(second)}});

    CX_CHECK(merged.shard_labels.size() == 2);
    CX_CHECK(merged.shard_labels[0] == "linux");
    CX_CHECK(merged.shard_labels[1] == "windows");
    CX_CHECK(merged.result.tests.size() == 2);
    CX_CHECK(merged.result.tests[0].info.id == merged.result.tests[1].info.id);
    CX_CHECK(merged.result.tests[0].status == Status::passed);
    CX_CHECK(merged.result.tests[1].status == Status::failed);
    CX_CHECK(merged.result.selected == 2);
    CX_CHECK(merged.result.passed == 1);
    CX_CHECK(merged.result.failed == 1);
    CX_CHECK(merged.result.repeat == 3);
    CX_CHECK(merged.result.elapsed_ns == 30);
    CX_CHECK(!merged.result.ok());
}

CX_TEST("merge", "retains partial failures registration issues and cancellation") {
    using namespace cx::test;
    auto first = shard_result("a", "pass", Status::passed, 1, 1, 4);
    first.error = "partial run error";
    first.cancelled = true;
    RegistrationIssue issue;
    issue.info.suite = "a";
    issue.info.name = "duplicate registration";
    issue.message = "duplicate test";
    first.registration_issues.push_back(issue);
    auto second = shard_result("b", "skip", Status::skipped, 1, 1, 5);

    auto merged = aggregate_runs({{"one", std::move(first)}, {"two", std::move(second)}});
    CX_CHECK(merged.result.tests.size() == 2);
    CX_CHECK(merged.result.registration_issues.size() == 1);
    CX_CHECK(merged.result.cancelled);
    CX_CHECK(merged.result.error.find("partial run error") != std::string::npos);
    CX_CHECK(merged.result.skipped == 1);
    CX_CHECK(merged.result.exit_code() == 2);
}

CX_TEST("merge", "reports through the existing formatter") {
    using namespace cx::test;
    auto merged = aggregate_runs({{"shard", shard_result("suite", "case", Status::passed, 1, 1, 7)}});
    CX_CHECK(merged.format(ReportFormat::json).find("\"selected\":1") != std::string::npos);
    CX_CHECK(merged.format(ReportFormat::junit).find("<testsuite") != std::string::npos);
    CX_CHECK(merged.format(ReportFormat::human).find("1 passed") != std::string::npos);
}

CX_TEST("merge", "reports count overflow") {
    using namespace cx::test;
    RunResult first;
    first.selected = (std::numeric_limits<std::size_t>::max)();
    auto second = shard_result("s", "n", Status::passed, 1, 1, 0);
    auto merged = aggregate_runs({{"max", std::move(first)}, {"extra", std::move(second)}});
    CX_CHECK(merged.result.selected == (std::numeric_limits<std::size_t>::max)());
    CX_CHECK(merged.result.error.find("selected count overflow") != std::string::npos);
    CX_CHECK(merged.result.exit_code() == 2);
}

CX_TEST("merge", "shard ranges and independent seeds are retained") {
    using namespace cx::test;
    auto first = shard_result("s", "a", Status::passed, 1, 1, 0);
    auto second = shard_result("s", "b", Status::passed, 1, 2, 0);
    first.seed = 42; second.seed = 99;
    auto merged = aggregate_runs({{"one\n",first}, {"two",second}});
    CX_CHECK(!merged.result.seed);
    CX_CHECK(merged.shard_ranges.size() == 2);
    CX_CHECK(merged.shard_ranges[0].test_begin == 0);
    CX_CHECK(merged.shard_ranges[0].test_count == 1);
    CX_CHECK(merged.shard_ranges[1].test_begin == 1);
    CX_CHECK(merged.shard_ranges[1].seed == 99);
    auto json = merged.format(ReportFormat::json);
    CX_CHECK(json.find("\"shards\":[{\"label\":\"one\\u000a\",\"test_begin\":0,\"test_count\":1,\"seed\":42}") != std::string::npos);
    second.seed = 42;
    CX_CHECK(aggregate_runs({{"one",first},{"two",second}}).result.seed == 42);
    second.seed.reset();
    CX_CHECK(!aggregate_runs({{"one",first},{"two",second}}).result.seed);
    CX_CHECK(aggregate_runs({}).result.repeat == 0);
}

CX_TEST("merge", "owns captured outputs of equal-ID shards") {
    using namespace cx::test;
    Registry first, second;
    CX_REQUIRE(first.add_function("same", "output", [](Context&) {
        std::cout.write("a\0b!", 4);
    }));
    CX_REQUIRE(second.add_function("same", "output", [](Context& ctx) {
        std::cerr.write("bad", 3);
        ctx.require(false, "failure");
    }));
    RunOptions options;
    options.capture_output = true;
    options.max_stdout_bytes = 3;
    options.max_stderr_bytes = 3;
    std::vector<RunShard> shards{{"one", run(first, options)}, {"two", run(second, options)}};
    auto merged = aggregate_runs(shards);
    CX_REQUIRE(merged.result.tests.size() == 2);
    CX_REQUIRE(merged.result.tests[0].output && merged.result.tests[1].output);
    CX_CHECK(merged.result.tests[0].info.id == merged.result.tests[1].info.id);
    CX_CHECK(merged.result.tests[0].output->stdout_bytes == std::string("a\0b", 3));
    CX_CHECK(merged.result.tests[0].output->stdout_truncated);
    CX_CHECK(merged.result.tests[1].output->stderr_bytes == "bad");
    CX_CHECK(!merged.result.tests[1].output->stderr_truncated);
    CX_CHECK(merged.result.exit_code() == 1 && merged.result.failed == 1);
    shards[0].label.clear();
    shards[0].result.tests[0].output->stdout_bytes.clear();
    shards[0].result.tests[0].output->stdout_truncated = false;
    shards[1].result.tests.clear();
    auto text = merged.format(ReportFormat::json);
    CX_CHECK(merged.shard_labels[0] == "one" && merged.shard_ranges[1].test_count == 1);
    CX_CHECK(merged.result.tests[0].output->stdout_bytes == std::string("a\0b", 3));
    CX_CHECK(merged.result.tests[0].output->stdout_truncated);
    CX_CHECK(merged.result.tests[1].output->stderr_bytes == "bad");
    CX_CHECK(text.find("\"stdout_bytes\":[97,0,98]") != std::string::npos);
    CX_CHECK(text.find("\"stderr_bytes\":[98,97,100]") != std::string::npos);
    CX_CHECK(text.find("\"exit_code\":1") != std::string::npos);
}


CX_TEST("merge", "canonical shard cancellation is one aggregate condition") {
    using namespace cx::test;
    const auto cancelled_run = [](const char* suite) {
        Registry registry;
        std::stop_source stop;
        registry.add_function(suite, "a", [&](Context&) { stop.request_stop(); });
        registry.add_function(suite, "b", [](Context& context) { context.fail("not executed"); });
        RunOptions options;
        options.stop = stop.get_token();
        return run(registry, options);
    };
    const auto one = cancelled_run("first");
    const auto two = cancelled_run("second");
    CX_REQUIRE(one.cancelled && two.cancelled && one.passed == 1 && two.passed == 1);
    auto merged = aggregate_runs({{"one",one},{"two",two}});
    CX_CHECK(merged.result.cancelled && merged.result.exit_code() == 2);
    CX_CHECK(merged.result.error == "test run cancelled");
    CX_CHECK(merged.result.tests.size() == 2 && merged.result.passed == 2);
    CX_CHECK(merged.shard_ranges[0].cancelled && merged.shard_ranges[1].cancelled);
    auto tap = merged.format(ReportFormat::tap);
    CX_CHECK(tap.starts_with("TAP version 13\n1..3\n"));
    CX_CHECK(tap.find("not ok 3 - run cancelled") != std::string::npos);
    CX_CHECK(tap.find("not ok 4") == std::string::npos);
    auto grouped = merged.format(ReportFormat::junit_suites);
    CX_CHECK(grouped.find("<testsuites tests=\"3\" failures=\"1\"") != std::string::npos);
    const auto json = merged.format(ReportFormat::json);
    CX_CHECK(json.find("\"shards\":[{\"label\":\"one\",\"test_begin\":0,\"test_count\":1,\"cancelled\":true}") != std::string::npos);
    CX_CHECK(json.find("{\"label\":\"two\",\"test_begin\":1,\"test_count\":1,\"cancelled\":true}") != std::string::npos);

    RunResult unrelated;
    unrelated.error = "test run cancelled"; // no cancellation flag
    auto independent = aggregate_runs({{"one",one},{"unrelated",unrelated}});
    CX_CHECK(independent.result.cancelled && independent.result.error != "test run cancelled");
    CX_CHECK(independent.result.error.find(unrelated.error) != std::string::npos);
    CX_CHECK(!independent.shard_ranges[1].cancelled);
    tap = independent.format(ReportFormat::tap);
    CX_CHECK(tap.starts_with("TAP version 13\n1..3\n"));
    CX_CHECK(tap.find("not ok 2 - run\n") != std::string::npos);
    CX_CHECK(tap.find("not ok 3 - run cancelled") != std::string::npos);
    unrelated.error = "independent error";
    independent = aggregate_runs({{"one",one},{"unrelated",unrelated}});
    CX_CHECK(independent.result.error == "independent error");
}

int main() { auto result = cx::test::run(); std::cout << cx::test::format_report(result, cx::test::ReportFormat::human); return result.exit_code(); }
