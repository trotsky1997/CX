// SPDX-License-Identifier: Apache-2.0
#include "native_workspace_test_reports.hpp"

#include <utility>

namespace cx {
namespace {
void append_run_error(std::string& destination, const string& message) {
    if (!destination.empty()) destination += '\n';
    destination += message;
}
} // namespace

bool NativeWorkspaceTestReports::successful() const {
    if (runs.empty() || !aggregate.result.ok()) return false;
    for (const auto& run : runs) {
        if (run.partial || !run.exit_status || *run.exit_status != 0 || !run.report ||
            !run.report->ok())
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
    if (runs.empty()) append_run_error(aggregate.result.error, "No native workspace test invocations");
    for (const auto& run : runs) {
        const string label = run.package + "/" + run.target + "@" + run.configuration;
        if (run.partial)
            append_run_error(aggregate.result.error, "Partial native test invocation: " + label);
        if (!run.report)
            append_run_error(aggregate.result.error, "Missing native test report: " + label);
        if (!run.exit_status)
            append_run_error(aggregate.result.error, "Missing native test exit status: " + label);
        if (run.report && run.exit_status && run.report->exit_code() != *run.exit_status)
            append_run_error(aggregate.result.error, "Native test exit status disagrees with report: " + label);
    }
    return {std::move(runs), std::move(aggregate)};
}

} // namespace cx
