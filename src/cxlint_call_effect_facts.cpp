#include "cxlint_call_effect_facts.hpp"

#include <limits>
#include <string>

namespace cx::lint {
namespace {

bool in_bounds(std::string_view source, CallEffectRange range) noexcept {
    return range.offset <= source.size() && range.length <= source.size() - range.offset;
}

} // namespace

CallEffectAnalysis call_effect_findings(std::string_view source,
                                        std::span<const CallEffectFact> facts) {
    CallEffectAnalysis result;
    result.findings.reserve(facts.size());
    result.omitted_non_returning_calls.reserve(facts.size());

    for (const CallEffectFact& fact : facts) {
        if (!fact.declared_by_cxc || !in_bounds(source, fact.call)) {
            continue;
        }

        if (fact.disposition == CallEffectDisposition::known_non_returning_call) {
            result.omitted_non_returning_calls.push_back(fact.call);
            continue;
        }

        if (!fact.standalone_expression_statement || !fact.nonvoid_result ||
            !in_bounds(source, fact.statement)) {
            continue;
        }

        Finding finding;
        finding.rule = std::string(ignored_nodiscard_call_rule);
        finding.message = "nodiscard call result is ignored";
        finding.severity = Severity::warning;
        finding.offset = fact.call.offset;
        finding.length = fact.call.length;
        result.findings.push_back(std::move(finding));
    }

    return result;
}

} // namespace cx::lint
