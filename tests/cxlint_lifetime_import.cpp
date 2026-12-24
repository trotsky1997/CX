// SPDX-License-Identifier: Apache-2.0
#include "cxlint_fact_import.hpp"
#include "cxlint.hpp"
#include <cassert>
using namespace cx;
using namespace cx::lint;
int main() {
    const string source = "moved local temporary resource";
    const auto span = [&](std::size_t begin, std::size_t length) { return Json{{"offset", begin}, {"length", length}}; };
    Json records = Json::array({
        {{"path", "local.cpp"}, {"kind", "use-after-move"}, {"use", span(0,5)}, {"objectName", "moved"}, {"objectWasMoved", true}, {"useIsAfterMove", true}},
        {{"path", "local.cpp"}, {"kind", "dangling-reference-return"}, {"returnExpression", span(6,5)}, {"objectName", "local"}, {"returnsReference", true}, {"refersToLocalStorage", true}, {"storageDiesAtReturn", true}},
        {{"path", "local.cpp"}, {"kind", "redundant-move-temporary"}, {"expression", span(12,9)}, {"removableMove", span(12,0)}, {"expressionIsTemporary", true}, {"moveIsRedundant", true}, {"removalPreservesSemantics", false}},
        {{"path", "local.cpp"}, {"kind", "discarded-owning-resource"}, {"expression", span(22,8)}, {"resourceType", "Handle"}, {"ownsResource", true}, {"resultIsDiscarded", true}, {"destructionLosesResource", true}}
    });
    std::vector<string> errors;
    const Json report{{"format", "cx-lint-typed-facts/1"}, {"facts", records}};
    const auto findings = import_typed_facts(source, "src/../local.cpp", report, errors);
    assert(errors.empty() && findings.size() == 4);
    assert(findings[0].rule == "cx.use-after-move" && findings[0].message.find("moved") != string::npos);
    assert(findings[1].rule == "cx.dangling-reference-return" && findings[1].severity == Severity::error);
    assert(findings[2].rule == "cx.redundant-move-temporary" && !findings[2].edit);
    assert(findings[3].rule == "cx.discarded-owning-resource" && findings[3].message.find("Handle") != string::npos);
    for (const auto& finding : findings) assert(!selected(finding.rule, "-cx.*"));
    auto missing_proof = report; missing_proof["facts"][0].erase("objectWasMoved");
    errors.clear();
    assert(import_typed_facts(source, "local.cpp", missing_proof, errors).size() == 3 && errors.size() == 1);
    auto negative = report; negative["facts"][0]["useIsAfterMove"] = false;
    errors.clear(); assert(import_typed_facts(source, "local.cpp", negative, errors).size() == 3 && errors.empty());
    errors.clear(); assert(import_typed_facts(source, "other.cpp", report, errors).empty() && errors.empty());
}
