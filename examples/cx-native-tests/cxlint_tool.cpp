// SPDX-License-Identifier: Apache-2.0
#include "cxlint.hpp"
#include "cxlint_typed_rules.hpp"
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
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

CX_TEST(cxlint, rule_selection_and_trailing_whitespace) {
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
}

CX_TEST(cxlint, safe_edit_application) {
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
}

CX_TEST(cxlint, typed_facts_produce_no_fix_findings) {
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
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
