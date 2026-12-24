#include "cxlint.hpp"

#include <cassert>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::vector<cx::lint::Finding> analyze_style(std::string_view source) {
    const auto lexed = cx::lint::lex(source);
    assert(!lexed.error);
    std::vector<cx::lint::Finding> findings;
    cx::lint::style_rules(source, lexed.tokens, findings);
    return findings;
}

const cx::lint::Finding* find_rule(const std::vector<cx::lint::Finding>& findings,
                                   std::string_view rule) {
    for (const auto& finding : findings) {
        if (finding.rule == rule) {
            return &finding;
        }
    }
    return nullptr;
}

void test_lf_trailing_whitespace_and_fix() {
    const std::string source = "int value;  \n";
    const auto findings = analyze_style(source);
    const auto* trailing = find_rule(findings, "cx.style.trailing-whitespace");
    assert(trailing != nullptr);
    assert(trailing->offset == 10);
    assert(trailing->length == 2);
    assert(trailing->edit);

    std::string error;
    const std::vector<cx::lint::Edit> edits{*trailing->edit};
    const auto fixed = cx::lint::apply_edits(source, edits, error);
    assert(fixed && *fixed == "int value;\n");
}

void test_crlf_and_bom_preserved() {
    const std::string source = "\xef\xbb\xbfint x; \r\n";
    const auto findings = analyze_style(source);
    const auto* trailing = find_rule(findings, "cx.style.trailing-whitespace");
    assert(trailing != nullptr);
    assert(trailing->offset == 9);
    assert(trailing->length == 1);
    assert(find_rule(findings, "cx.style.final-newline") == nullptr);
    std::string error;
    const std::vector<cx::lint::Edit> edits{*trailing->edit};
    const auto fixed = cx::lint::apply_edits(source, edits, error);
    assert(fixed && *fixed == "\xef\xbb\xbfint x;\r\n");
}

void test_whitespace_only_line() {
    const std::string source = "  \n";
    const auto findings = analyze_style(source);
    const auto* trailing = find_rule(findings, "cx.style.trailing-whitespace");
    assert(trailing != nullptr);
    assert(trailing->offset == 0 && trailing->length == 2);
}

void test_raw_literal_is_opaque() {
    const std::string source = "const char* s = R\"tag(text  \nmore)tag\";\n";
    const auto findings = analyze_style(source);
    assert(find_rule(findings, "cx.style.trailing-whitespace") == nullptr);
    assert(find_rule(findings, "cx.style.final-newline") == nullptr);
}

void test_preprocessor_continuation_is_not_edited() {
    const std::string source = "#define VALUE x\\\n  \nint y;";
    const auto findings = analyze_style(source);
    assert(find_rule(findings, "cx.style.trailing-whitespace") == nullptr);
    const auto* final_newline = find_rule(findings, "cx.style.final-newline");
    assert(final_newline != nullptr);
    assert(final_newline->offset == source.size());
}

void test_tab_indentation_detection() {
    const std::string source = "\tint value;\n";
    const auto findings = analyze_style(source);
    const auto* tab = find_rule(findings, "cx.style.tabs-indent");
    assert(tab != nullptr);
    assert(tab->offset == 0 && tab->length == 1);
    assert(!tab->edit);
}

void test_final_newline_offsets_and_continuation_guard() {
    const std::string source = "int x;";
    const auto findings = analyze_style(source);
    const auto* newline = find_rule(findings, "cx.style.final-newline");
    assert(newline != nullptr);
    assert(newline->offset == source.size() && newline->length == 0);
    assert(newline->edit && newline->edit->replacement == "\n");

    const auto continued = analyze_style("#define X x\\");
    assert(find_rule(continued, "cx.style.final-newline") == nullptr);
}

} // namespace

int main() {
    test_lf_trailing_whitespace_and_fix();
    test_crlf_and_bom_preserved();
    test_whitespace_only_line();
    test_raw_literal_is_opaque();
    test_preprocessor_continuation_is_not_edited();
    test_tab_indentation_detection();
    test_final_newline_offsets_and_continuation_guard();
}
