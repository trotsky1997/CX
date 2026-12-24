// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxlint.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {

// Offsets and lengths are bytes in the original owning document.
struct DiagnosticRange {
    std::size_t offset = 0;
    std::size_t length = 0;
};

// Source identities must use the same spelling as the producer's document
// identity. Matching is exact and does not resolve paths or expand patterns.
struct RuleSeverityRecord {
    std::string rule;
    std::string source_path;
    Severity severity = Severity::warning;
};

struct RangeSuppressionRecord {
    std::string rule;
    std::string source_path;
    DiagnosticRange range;
    std::string reason;
};

// The compiler adapter supplies its stable diagnostic code and actual byte
// range. Display text is never used to identify a rule or infer a range.
struct CompilerDiagnostic {
    std::string code;
    std::string source_path;
    DiagnosticRange range;
    Severity severity = Severity::warning;
    std::string message;
};

struct ScopedFinding {
    std::string source_path;
    Finding finding;
};

struct SuppressedFinding {
    ScopedFinding diagnostic;
    RangeSuppressionRecord suppression;
    std::string explanation;
};

struct ScopeFilterResult {
    std::vector<ScopedFinding> visible;
    std::vector<SuppressedFinding> suppressed;
};

ScopedFinding compiler_scoped_finding(const CompilerDiagnostic& diagnostic);

// Only explicit records for the exact rule and document apply. A suppression
// must contain the entire diagnostic range and provide a reason. Severity
// overrides are applied in input order, with the last matching record winning.
// The input findings and all unrelated finding fields remain unchanged.
ScopeFilterResult filter_diagnostic_scopes(
    std::span<const ScopedFinding> findings,
    std::span<const RuleSeverityRecord> severities,
    std::span<const RangeSuppressionRecord> suppressions);

} // namespace cx::lint
