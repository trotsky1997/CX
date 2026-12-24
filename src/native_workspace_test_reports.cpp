// SPDX-License-Identifier: Apache-2.0
#include "native_workspace_test_reports.hpp"

#include <utility>

namespace cx {

bool NativeWorkspaceTestReports::successful() const {
    if (runs.empty()) return false;
    for (const auto& run : runs) {
        if (run.partial || !run.exit_status || *run.exit_status != 0 || !run.report)
            return false;
    }
    return true;
}

std::string NativeWorkspaceTestReports::format(test::ReportFormat format) const {
    return aggregate.format(format);
}

NativeWorkspaceTestReports aggregate_native_workspace_test_reports(
    std::vector<NativeWorkspaceTestRun> runs) {
    std::vector<test::RunShard> shards;
    shards.reserve(runs.size());
    for (const auto& run : runs) {
        if (!run.report) continue;
        // Labels identify invocations without changing the runner's test IDs.
        // JSON escaping makes the label unambiguous even for names containing
        // separators. The original fields remain available in runs.
        const string label = Json::array({run.package, run.target, run.configuration}).dump();
        shards.push_back(test::RunShard{label, *run.report});
    }
    auto aggregate = test::aggregate_runs(shards);
    return {std::move(runs), std::move(aggregate)};
}

} // namespace cx
