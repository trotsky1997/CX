// SPDX-License-Identifier: Apache-2.0
#include "../src/native_workspace_test_reports.hpp"

#include <cassert>
#include <utility>

int main() {
    using namespace cx;

    NativeWorkspaceTestRun first;
    first.package = "alpha";
    first.target = "unit";
    first.configuration = "debug";
    first.project = {{"name", "alpha"}};
    first.exit_status = 0;
    first.report.emplace();

    NativeWorkspaceTestRun second;
    second.package = "beta";
    second.target = "integration";
    second.configuration = "release";
    second.exit_status = 1;
    second.partial = true;
    second.report.emplace();

    auto reports = aggregate_native_workspace_test_reports({first, second});
    assert(reports.runs.size() == 2);
    assert(reports.runs[0].project == first.project);
    assert(reports.runs[1].exit_status == 1);
    assert(reports.runs[1].partial);
    assert(reports.runs[1].report.has_value());
    assert(reports.aggregate.shard_labels.size() == 2);
    assert(Json::parse(reports.aggregate.shard_labels[0]) ==
           Json::array({"alpha", "unit", "debug"}));
    assert(Json::parse(reports.aggregate.shard_labels[1]) ==
           Json::array({"beta", "integration", "release"}));
    assert(!reports.successful());

    second.report.reset();
    auto missing = aggregate_native_workspace_test_reports({first, second});
    assert(missing.runs.size() == 2);
    assert(!missing.runs[1].report);
    assert(missing.aggregate.shard_labels.size() == 1);
    assert(!missing.successful());

    auto repeated = aggregate_native_workspace_test_reports({first, first});
    assert(repeated.aggregate.shard_labels.size() == 2);
    assert(repeated.aggregate.shard_labels[0] == repeated.aggregate.shard_labels[1]);
    assert(repeated.successful());
    auto none = aggregate_native_workspace_test_reports({});
    assert(!none.successful() && none.aggregate.result.exit_code() == 2);
    assert(Json::parse(none.format(test::ReportFormat::json)).at("ok") == false);

    auto reported_failure = first;
    reported_failure.report->failed = 1;
    auto contradictory = aggregate_native_workspace_test_reports({reported_failure});
    assert(!contradictory.successful());
    assert(contradictory.aggregate.result.error.find("disagrees") != string::npos);
    auto json = Json::parse(contradictory.format(test::ReportFormat::json));
    assert(json.at("exit_code") == 2 && json.at("ok") == false);
    reported_failure.exit_status = 1;
    auto agreed_failure = aggregate_native_workspace_test_reports({reported_failure});
    assert(!agreed_failure.successful() && agreed_failure.aggregate.result.exit_code() == 1);
    assert(agreed_failure.aggregate.result.error.empty());

    auto incomplete = first;
    incomplete.partial = true;
    auto partial = aggregate_native_workspace_test_reports({incomplete});
    assert(!partial.successful() && partial.aggregate.result.exit_code() == 2);
    incomplete.partial = false;
    incomplete.exit_status.reset();
    auto absent_exit = aggregate_native_workspace_test_reports({incomplete});
    assert(!absent_exit.successful() && absent_exit.aggregate.result.exit_code() == 2);
    incomplete.exit_status = 0;
    incomplete.report.reset();
    auto absent_report = aggregate_native_workspace_test_reports({incomplete});
    assert(!absent_report.successful() && absent_report.aggregate.result.exit_code() == 2);
    assert(absent_report.aggregate.result.tests.empty() && absent_report.aggregate.shard_labels.empty());
    assert(Json::parse(repeated.format(test::ReportFormat::json)).at("ok") == true);
}
