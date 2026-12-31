// SPDX-License-Identifier: Apache-2.0
#include "cxlint.hpp"
#include "cxlint_typed_rules.hpp"
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <cx/json_profile.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace {

const cx::lint::Rule* rule_containing(std::string_view word) {
    for (const auto& rule : cx::lint::rules()) {
        if (rule.id.find(word) != std::string_view::npos ||
            rule.description.find(word) != std::string_view::npos) {
            return &rule;
        }
    }
    return nullptr;
}

nlohmann::json observed(const cx::lint::Finding& f) {
    nlohmann::json result={{"rule",f.rule},{"offset",f.offset},{"length",f.length},
                           {"severity",cx::lint::severity_name(f.severity)}};
    if (f.edit) result["edit"]={{"offset",f.edit->offset},{"length",f.edit->length},{"replacement",f.edit->replacement}};
    else result["edit"]=nullptr;
    return result;
}

CX_TEST("cxlint", "rule_selection_and_trailing_whitespace") {
    const auto* trailing = rule_containing("trailing");
    CX_REQUIRE(trailing != nullptr);

    constexpr std::string_view source = "int value = 1;  \n";
    const auto findings = cx::lint::analyze(source, trailing->id);
    CX_REQUIRE(!findings.empty());

    bool found_selected_rule = false;
    for (const auto& finding : findings) {
        CX_CHECK(finding.rule == trailing->id);
        if (finding.rule == trailing->id) found_selected_rule = true;
    }
    CX_CHECK(found_selected_rule);

    const auto excluded = cx::lint::analyze(source, "-" + std::string(trailing->id));
    for (const auto& finding : excluded) CX_CHECK(finding.rule != trailing->id);
    nlohmann::json result={{"selected",nlohmann::json::array()},{"excluded_matches",0}};
    for (const auto& f : findings) result["selected"].push_back(observed(f));
    for (const auto& f : excluded) if (f.rule==trailing->id) result["excluded_matches"]=result["excluded_matches"].get<int>()+1;
    std::cout << result.dump();
}

CX_TEST("cxlint", "safe_edit_application") {
    constexpr std::string_view source = "int value = 1;  \n";
    const auto findings = cx::lint::analyze(source);
    std::vector<cx::lint::Edit> edits;
    for (const auto& finding : findings) {
        if (finding.edit) edits.push_back(*finding.edit);
    }
    CX_REQUIRE(!edits.empty());

    std::string error;
    const auto edited = cx::lint::apply_edits(source, edits, error);
    CX_REQUIRE(edited.has_value());
    CX_CHECK(edited->find("  \n") == std::string::npos);
    CX_CHECK(edited->find("int value = 1;") != std::string::npos);
    auto captured=nlohmann::json::array();
    for (const auto& e : edits) captured.push_back({{"offset",e.offset},{"length",e.length},{"replacement",e.replacement}});
    std::cout << nlohmann::json{{"edited",*edited},{"edits",captured}}.dump();
}

CX_TEST("cxlint", "typed_facts_produce_no_fix_findings") {
    constexpr std::string_view source = "consume(result);\n";
    const cx::lint::TypedFact fact = cx::lint::IgnoredResultFact{
        {8, 6}, {0, 16}, true, true, true
    };
    const std::vector<cx::lint::TypedFact> facts{fact};
    const auto findings = cx::lint::typed_rule_findings(source, facts);
    CX_REQUIRE(!findings.empty());
    for (const auto& finding : findings) {
        CX_CHECK(!finding.edit.has_value());
        CX_CHECK(finding.offset <= source.size());
        CX_CHECK(finding.length <= source.size() - finding.offset);
    }
    auto result=nlohmann::json::array();
    for (const auto& f : findings) result.push_back(observed(f));
    std::cout << result.dump();
}

CX_TEST("cxlint", "standalone_ignored_result_preserves_statement_tokens") {
    constexpr std::string_view source = "  f() \t; ";
    const std::vector<cx::lint::TypedFact> facts{
        cx::lint::IgnoredResultFact{{2, 3}, {0, source.size()}, true, true, true}};
    const auto findings = cx::lint::typed_rule_findings(source, facts);
    CX_REQUIRE(findings.size() == 1);
    CX_REQUIRE(findings[0].edit.has_value());
    CX_CHECK(findings[0].edit->replacement == "  (void)(f()) \t; ");
    std::string error;
    std::vector<cx::lint::Edit> edits{*findings[0].edit};
    const auto applied=cx::lint::apply_edits(source,edits,error);
    CX_REQUIRE(applied);
    CX_CHECK(*applied == "  (void)(f()) \t; ");
    std::cout << nlohmann::json{{"finding",observed(findings[0])},{"applied",*applied}}.dump();
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
