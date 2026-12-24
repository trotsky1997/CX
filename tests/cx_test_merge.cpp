// SPDX-License-Identifier: Apache-2.0
#include <cx/test/merge.hpp>
#include <cx/test/unit.hpp>

#include <limits>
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
