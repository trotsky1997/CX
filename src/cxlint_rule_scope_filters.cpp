// SPDX-License-Identifier: Apache-2.0
#include "cxlint_rule_scope_filters.hpp"

#include <limits>
#include <utility>

namespace cx::lint {
namespace {

bool valid_range(DiagnosticRange range) {
    return range.length <= std::numeric_limits<std::size_t>::max() - range.offset;
}

bool contains_range(DiagnosticRange outer, DiagnosticRange inner) {
    if (!valid_range(outer) || !valid_range(inner) || inner.offset < outer.offset)
        return false;
    const auto relative = inner.offset - outer.offset;
    return relative <= outer.length && inner.length <= outer.length - relative;
}

bool same_scope(std::string_view rule, std::string_view source,
                std::string_view record_rule, std::string_view record_source) {
    return !rule.empty() && !source.empty() && rule == record_rule && source == record_source;
}

} // namespace

ScopedFinding compiler_scoped_finding(const CompilerDiagnostic& diagnostic) {
    Finding finding{};
    finding.rule = diagnostic.code;
    finding.offset = diagnostic.range.offset;
    finding.length = diagnostic.range.length;
    finding.severity = diagnostic.severity;
    finding.message = diagnostic.message;
    return {diagnostic.source_path, std::move(finding)};
}

ScopeFilterResult filter_diagnostic_scopes(
    std::span<const ScopedFinding> findings,
    std::span<const RuleSeverityRecord> severities,
    std::span<const RangeSuppressionRecord> suppressions) {
    ScopeFilterResult result;
    for (const auto& original : findings) {
        ScopedFinding current = original;
        auto& finding = current.finding;
        for (const auto& record : severities) {
            if (same_scope(finding.rule, current.source_path, record.rule, record.source_path))
                finding.severity = record.severity;
        }

        const DiagnosticRange actual{finding.offset, finding.length};
        const RangeSuppressionRecord* matched = nullptr;
        for (const auto& record : suppressions) {
            if (record.reason.find_first_not_of(" \t\r\n\f\v") == std::string::npos ||
                !same_scope(finding.rule, current.source_path, record.rule, record.source_path))
                continue;
            if (contains_range(record.range, actual)) {
                matched = &record;
                break;
            }
        }
        if (matched) {
            auto explanation = "Suppressed " + finding.rule + " in " + current.source_path +
                " by explicit range [" + std::to_string(matched->range.offset) + ", " +
                std::to_string(matched->range.offset + matched->range.length) + "): " + matched->reason;
            result.suppressed.push_back({std::move(current), *matched, std::move(explanation)});
        } else {
            result.visible.push_back(std::move(current));
        }
    }
    return result;
}

} // namespace cx::lint
