// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <set>
#include <vector>

namespace cx::analyzer {
struct DiagnosticSuppression {
    std::string code;
    std::string source;
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string reason;
};

// Policies apply to owned analyze() reports. Unspecified severities retain the
// compiler/analyzer severity. Groups and overrides never establish safety.
struct DiagnosticPolicy {
    std::map<std::string, std::string> severity_overrides;
    std::optional<std::set<std::string>> enabled_groups;
    std::optional<std::size_t> max_diagnostics;
    std::optional<std::size_t> max_per_rule;
    std::vector<DiagnosticSuppression> suppressions;
};

// Suppressions contain code, source, begin, end and reason. Ranges are
// half-open byte ranges in the exact source spelling used by diagnostics.
DiagnosticPolicy policy_from_json(const Json& config);

// Takes ownership of a report and returns the filtered report. Retained
// diagnostics gain rawSeverity when a severity override is applied.
Json apply_diagnostic_policy(Json report, const DiagnosticPolicy& policy);
}
