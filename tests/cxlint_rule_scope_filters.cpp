// SPDX-License-Identifier: Apache-2.0
#include "cxlint_rule_scope_filters.hpp"

#include <cassert>
#include <limits>
#include <vector>

// Source-only tests. The parent test runner can call this entry point.
void test_cxlint_rule_scope_filters() {
    using namespace cx::lint;
    const CompilerDiagnostic diagnostic{"CXC-123", "src/a.cpp", {12, 4},
                                        Severity::warning, "original diagnostic"};
    const auto imported = compiler_scoped_finding(diagnostic);
    assert(imported.source_path == "src/a.cpp");
    assert(imported.finding.rule == "CXC-123");
    assert(imported.finding.offset == 12 && imported.finding.length == 4);
    assert(imported.finding.severity == Severity::warning);
    assert(imported.finding.message == "original diagnostic");

    auto other_rule = imported;
    other_rule.finding.rule = "CXC-123-extra";
    auto other_document = imported;
    other_document.source_path = "src/b.cpp";
    auto outside = imported;
    outside.finding.offset = 19;
    auto before = imported;
    before.finding.offset = 9;
    const std::vector<ScopedFinding> findings{imported, other_rule, other_document, outside, before};
    const std::vector<RuleSeverityRecord> severities{
        {"CXC-123", "src/a.cpp", Severity::error}
    };
    const std::vector<RangeSuppressionRecord> suppressions{
        {"CXC-123", "src/a.cpp", {10, 8}, "Reviewed generated expression"}
    };
    const auto filtered = filter_diagnostic_scopes(findings, severities, suppressions);
    assert(filtered.suppressed.size() == 1);
    assert(filtered.visible.size() == 4);
    assert(filtered.suppressed[0].diagnostic.finding.severity == Severity::error);
    assert(filtered.suppressed[0].suppression.reason == "Reviewed generated expression");
    assert(filtered.suppressed[0].explanation.find("Reviewed generated expression") != std::string::npos);
    assert(filtered.visible[0].finding.rule == "CXC-123-extra");
    assert(filtered.visible[0].finding.severity == Severity::warning);
    assert(filtered.visible[1].source_path == "src/b.cpp");
    assert(filtered.visible[1].finding.severity == Severity::warning);
    assert(filtered.visible[2].finding.offset == 19);
    assert(filtered.visible[2].finding.severity == Severity::error);
    assert(filtered.visible[3].finding.offset == 9);
    assert(findings[0].finding.severity == Severity::warning);

    const std::vector<RangeSuppressionRecord> partial{
        {"CXC-123", "src/a.cpp", {12, 3}, "partial overlap"},
        {"CXC-123", "src/a.cpp", {12, 4}, ""},
        {"CXC-123", "src/b.cpp", {12, 4}, "different document"},
        {"CXC-*", "src/a.cpp", {12, 4}, "wildcard"}
    };
    const std::vector<ScopedFinding> one{imported};
    const auto untouched = filter_diagnostic_scopes(one, {}, partial);
    assert(untouched.visible.size() == 1 && untouched.suppressed.empty());

    const std::vector<RangeSuppressionRecord> blank{
        {"CXC-123", "src/a.cpp", {12, 4}, " \t\r\n\f\v"}
    };
    assert(filter_diagnostic_scopes(one, {}, blank).visible.size() == 1);
    auto justified = blank;
    justified.front().reason = "  generated code ";
    const auto justified_result = filter_diagnostic_scopes(one, {}, justified);
    assert(justified_result.suppressed.size() == 1);
    assert(justified_result.suppressed.front().suppression.reason == "  generated code ");

    const auto maximum = std::numeric_limits<std::size_t>::max();
    auto overflowing = imported;
    overflowing.finding.offset = maximum - 1;
    overflowing.finding.length = 4;
    const std::vector<ScopedFinding> invalid{overflowing};
    const std::vector<RangeSuppressionRecord> overflow_records{
        {"CXC-123", "src/a.cpp", {maximum - 2, 8}, "invalid range"}
    };
    const auto safe = filter_diagnostic_scopes(invalid, {}, overflow_records);
    assert(safe.visible.size() == 1 && safe.suppressed.empty());

    const std::vector<RangeSuppressionRecord> exact{
        {"CXC-123", "src/a.cpp", {12, 4}, "exact range"}
    };
    const auto boundary = filter_diagnostic_scopes(one, {}, exact);
    assert(boundary.visible.empty() && boundary.suppressed.size() == 1);
}

int main() { test_cxlint_rule_scope_filters(); }
