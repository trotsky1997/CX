#include "cxlint_noexcept_facts.hpp"

#include <utility>

namespace cx::lint {

std::vector<Finding> noexcept_rule_findings(std::string_view source,
                                            std::span<const NoexceptThrowFact> facts) {
    std::vector<Finding> findings;
    for (const auto& fact : facts) {
        if (fact.boundary != NoexceptBoundaryState::nonthrowing ||
            fact.escape != ThrowEscapeState::escapes_boundary) {
            continue;
        }

        const auto range = fact.throw_expression;
        if (range.length == 0 || range.offset > source.size() ||
            range.length > source.size() - range.offset) {
            continue;
        }

        Finding finding;
        finding.rule = noexcept_throw_rule_id;
        finding.message = "Throw escapes a noexcept boundary and causes termination.";
        finding.severity = Severity::warning;
        finding.offset = range.offset;
        finding.length = range.length;
        findings.push_back(std::move(finding));
    }
    return findings;
}

} // namespace cx::lint
