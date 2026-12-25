#include "cxlint_typed_rules.hpp"

#include <cassert>
#include <string>
#include <string_view>
#include <vector>

int main() {
    using namespace cx::lint;
    constexpr std::string_view source = "f(); int x = y; if (x < 0) {} int x;";
    std::vector<TypedFact> facts;
    facts.emplace_back(IgnoredResultFact{{0, 3}, {0, 4}, true, true, true});
    facts.emplace_back(NarrowingFact{{9, 9}, "long", "int", true});
    facts.emplace_back(ImpossibleComparisonFact{{19, 7}, "unsigned value is never negative", true});
    facts.emplace_back(LocalShadowFact{{31, 5}, "x", "outer x", true, true});

    const auto findings = typed_rule_findings(source, facts);
    assert(findings.size() == 4);
    assert(findings[0].rule == "cx.ignored-result");
    assert(findings[0].offset == 0 && findings[0].length == 3);
    assert(findings[0].edit);
    assert(findings[0].edit->offset == 0 && findings[0].edit->length == 4);
    assert(findings[0].edit->replacement == "(void)(f());");
    std::string fixed(source);
    fixed.replace(findings[0].edit->offset, findings[0].edit->length,
                  findings[0].edit->replacement);
    assert(fixed == "(void)(f()); int x = y; if (x < 0) {} int x;");
    assert(findings[1].rule == "cx.narrowing-conversion");
    assert(findings[2].rule == "cx.impossible-comparison");
    assert(findings[3].rule == "cx.local-shadow");

    std::vector<TypedFact> unproven{
        NarrowingFact{{0, 1}, "int", "long", false},
        ImpossibleComparisonFact{{0, 1}, "", false},
        LocalShadowFact{{0, 1}, "x", "x", true, false},
        IgnoredResultFact{{source.size(), 2}, {0, 1}, true, false, true}};
    assert(typed_rule_findings(source, unproven).empty());

    constexpr std::string_view nested = "consume(result);";
    const std::vector<TypedFact> nested_fact{IgnoredResultFact{{8,6},{0,16},true,true,true}};
    const auto nested_findings = typed_rule_findings(nested,nested_fact);
    assert(nested_findings.size()==1 && !nested_findings[0].edit);
    for (const std::string gap : {" /* keep */ ", "\r\n", "\t/* ; x */"}) {
        const std::string statement = gap + "f()" + gap + ";" + gap;
        const std::vector<TypedFact> full{IgnoredResultFact{{gap.size(),3},{0,statement.size()},true,false,true}};
        auto proof = typed_rule_findings(statement,full);
        assert(proof.size()==1 && proof.front().edit &&
               proof.front().edit->replacement == gap+"(void)(f())"+gap+";"+gap);
    }
    for (const std::string tail : {" + g();", " // keep", " /* open", " /* \\ */;"}) {
        const std::string statement="f()"+tail;
        const std::vector<TypedFact> full{IgnoredResultFact{{0,3},{0,statement.size()},true,false,true}};
        const auto proof=typed_rule_findings(statement,full);
        assert(proof.size()==1 && !proof.front().edit);
    }
    constexpr std::string_view optional_source = "x.value();";
    std::vector<TypedFact> optional_facts{
        OptionalValueAccessFact{{0, 9}, true, true, false}};
    const auto optional_findings = typed_rule_findings(optional_source, optional_facts);
    assert(optional_findings.size() == 1);
    assert(optional_findings[0].rule == "cx.optional.unchecked-value");
    assert(optional_findings[0].severity == Severity::warning);
    assert(optional_findings[0].offset == 0 && optional_findings[0].length == 9);
    assert(!optional_findings[0].edit);

    std::vector<TypedFact> excluded_optional_facts{
        OptionalValueAccessFact{{0, 9}, false, true, false},
        OptionalValueAccessFact{{0, 9}, true, false, false},
        OptionalValueAccessFact{{0, 9}, true, true, true},
        OptionalValueAccessFact{{optional_source.size(), 1}, true, true, false},
        OptionalValueAccessFact{{optional_source.size() + 1, 0}, true, true, false}};
    assert(typed_rule_findings(optional_source, excluded_optional_facts).empty());
}
