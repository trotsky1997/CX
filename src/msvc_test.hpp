// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx_test_runner.hpp"

namespace cx::msvc {
struct CxTestInvocation {
    string id;
    Json action, configuration;
};
struct CxTestExecution {
    CxTestInvocation invocation;
    internal::ProcessResult process;
    bool stdout_truncated = false, stderr_truncated = false;
    std::optional<std::uint32_t> native_exit_code;
};
// Uses the actual selected native target and run_action; does not execute tools.
std::vector<CxTestInvocation> cx_test_invocations(const Json& plan, const Options&);
Json cx_test_list(const Json& plan, const std::vector<CxTestInvocation>&);
// Preserves real child reports/exits and aggregates the same logical-case model
// used by the GNU/CXC native Suite adapter.
Json cx_test_report(const Json& built, const std::vector<CxTestExecution>&);
} // namespace cx::msvc
