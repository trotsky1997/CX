// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"
#include <cx/test/merge.hpp>
#include <optional>
#include <vector>

namespace cx {

// One explicit native test invocation. Owns the runner result even when the
// process terminated before completing its selected tests.
struct NativeWorkspaceTestRun {
    string package;
    string target;
    string configuration;
    Json project = Json::object();
    std::optional<int> exit_status;
    bool partial = false;
    std::optional<test::RunResult> report;
};

// Invocation metadata remains available alongside the conventional cx-test
// aggregate. Duplicate test IDs and repeated invocations are retained.
struct NativeWorkspaceTestReports {
    std::vector<NativeWorkspaceTestRun> runs;
    test::AggregateResult aggregate;

    [[nodiscard]] bool successful() const;
    [[nodiscard]] std::string format(test::ReportFormat format) const;
};

[[nodiscard]] NativeWorkspaceTestReports aggregate_native_workspace_test_reports(
    std::vector<NativeWorkspaceTestRun> runs);

} // namespace cx
