#include "cxlint_call_effect_facts.hpp"

#include <cassert>
#include <string_view>
#include <vector>

using namespace cx::lint;

int main() {
    constexpr std::string_view source = "int value = compute();\nstop();\n";
    const std::vector<CallEffectFact> facts{
        {{13, 9}, {0, 21}, CallEffectDisposition::ignored_nodiscard_result,
         true, true, true},
        {{22, 6}, {22, 7}, CallEffectDisposition::known_non_returning_call,
         true, false, false}
    };

    const CallEffectAnalysis analysis = call_effect_findings(source, facts);
    assert(analysis.findings.size() == 1);
    assert(analysis.findings[0].rule == ignored_nodiscard_call_rule);
    assert(analysis.findings[0].message == "nodiscard call result is ignored");
    assert(analysis.findings[0].severity == Severity::warning);
    assert(analysis.findings[0].offset == 13);
    assert(analysis.findings[0].length == 9);
    assert(analysis.omitted_non_returning_calls.size() == 1);
    assert(analysis.omitted_non_returning_calls[0].offset == 22);

    const std::vector<CallEffectFact> unproven{
        {{13, 9}, {0, 21}, CallEffectDisposition::ignored_nodiscard_result,
         false, true, true},
        {{13, 9}, {0, 21}, CallEffectDisposition::ignored_nodiscard_result,
         true, false, true},
        {{13, 9}, {0, 21}, CallEffectDisposition::ignored_nodiscard_result,
         true, true, false},
        {{13, 9}, {0, 21}, CallEffectDisposition::ignored_nodiscard_result,
         true, true, true}
    };
    const CallEffectAnalysis conservative = call_effect_findings(source, unproven);
    assert(conservative.findings.size() == 1);
    assert(conservative.findings[0].rule == ignored_nodiscard_call_rule);

    const std::vector<CallEffectFact> invalid_ranges{
        {{source.size(), 1}, {0, source.size()},
         CallEffectDisposition::ignored_nodiscard_result, true, true, true},
        {{22, 6}, {source.size(), 1},
         CallEffectDisposition::ignored_nodiscard_result, true, true, true}
    };
    const CallEffectAnalysis invalid = call_effect_findings(source, invalid_ranges);
    assert(invalid.findings.empty());

    const std::vector<CallEffectFact> omitted{
        {{22, 6}, {22, 7}, CallEffectDisposition::known_non_returning_call,
         false, false, false},
        {{22, 6}, {22, 7}, CallEffectDisposition::known_non_returning_call,
         true, false, false}
    };
    const CallEffectAnalysis omission = call_effect_findings(source, omitted);
    assert(omission.findings.empty());
    assert(omission.omitted_non_returning_calls.size() == 1);
    assert(known_non_returning_call_omission == "CXLINT_CALL_NORETURN_OMITTED");
}
