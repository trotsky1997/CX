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
    assert(!aggregate_native_workspace_test_reports({}).successful());
}
