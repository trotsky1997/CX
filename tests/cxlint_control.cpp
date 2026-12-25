#include "cxlint.hpp"

#include <cassert>
#include <string_view>
#include <vector>

namespace {

std::vector<cx::lint::Finding> analyze_control(std::string_view source) {
    const cx::lint::Lexed lexed = cx::lint::lex(source);
    assert(!lexed.error.has_value());
    std::vector<cx::lint::Finding> findings;
    cx::lint::control_rules(source, lexed.tokens, findings);
    return findings;
}

std::size_t count_rule(const std::vector<cx::lint::Finding>& findings,
                       std::string_view rule) {
    std::size_t count = 0;
    for (const auto& finding : findings) {
        if (finding.rule == rule) ++count;
    }
    return count;
}

const cx::lint::Finding* first_rule(const std::vector<cx::lint::Finding>& findings,
                                    std::string_view rule) {
    for (const auto& finding : findings) {
        if (finding.rule == rule) return &finding;
    }
    return nullptr;
}

} // namespace

int main() {
    using namespace cx::lint;
    constexpr std::string_view empty_rule = "cx.control.empty-controlled-statement";
    constexpr std::string_view duplicate_rule = "cx.control.duplicate-terminator";

    {
        constexpr std::string_view source = "if (ready); { work(); }";
        const auto findings = analyze_control(source);
        const Finding* finding = first_rule(findings, empty_rule);
        assert(finding != nullptr);
        assert(finding->severity == Severity::warning);
        assert(finding->offset == source.find(';'));
        assert(finding->length == 1);
        assert(!finding->edit.has_value());
    }
    {
        constexpr std::string_view source = "while (ready); { work(); } for (int i=0; i<1; ++i); { work(); }";
        const auto findings = analyze_control(source);
        assert(count_rule(findings, empty_rule) == 2);
        assert(!first_rule(findings, empty_rule)->edit.has_value());
    }
    {
        constexpr std::string_view source = "if (ready); /* same line */ { work(); }";
        const auto findings = analyze_control(source);
        assert(count_rule(findings, empty_rule) == 1);
        assert(first_rule(findings, empty_rule)->offset == source.find(';'));
    }
    for (std::string_view source : {"if (ready);\n{ work(); }",
                                   "while (ready);\r\n{ work(); }",
                                   "for (;;); /* gap\n */ { work(); }"}) {
        assert(count_rule(analyze_control(source), empty_rule) == 0);
    }
    {
        constexpr std::string_view source = "if (ready) {}";
        assert(count_rule(analyze_control(source), empty_rule) == 0);
    }
    {
        constexpr std::string_view source = "do { work(); } while (ready);";
        assert(count_rule(analyze_control(source), empty_rule) == 0);
    }
    {
        constexpr std::string_view source = "for (int i = 0; i < 3; ++i) { work(); }";
        assert(count_rule(analyze_control(source), empty_rule) == 0);
    }
    {
        constexpr std::string_view source = "if (outer && check(inner[0])); { work(); }";
        const auto findings = analyze_control(source);
        const Finding* finding = first_rule(findings, empty_rule);
        assert(finding != nullptr);
        assert(finding->offset == source.find(';'));
        assert(finding->length == 1);
    }
    {
        constexpr std::string_view source = "if (ready) /* comment */ ; { work(); }";
        assert(count_rule(analyze_control(source), empty_rule) == 1);
    }
    {
        constexpr std::string_view source = "#define EMPTY if (x); { y; }\nvoid f() { }";
        assert(count_rule(analyze_control(source), empty_rule) == 0);
    }
    {
        constexpr std::string_view source = "void f() { break; break; continue; continue; return; return; }";
        const auto findings = analyze_control(source);
        assert(count_rule(findings, duplicate_rule) == 3);
        const Finding* finding = first_rule(findings, duplicate_rule);
        assert(finding != nullptr);
        assert(finding->offset == source.find("break;", source.find("break;") + 1));
        assert(finding->length == std::string_view("break;").size());
        assert(!finding->edit.has_value());
    }
    {
        constexpr std::string_view source = "void f() { return; /* gap */ return; }";
        const auto findings = analyze_control(source);
        const Finding* finding = first_rule(findings, duplicate_rule);
        assert(finding != nullptr);
        assert(finding->offset == source.rfind("return;"));
        assert(finding->length == std::string_view("return;").size());
    }
    {
        constexpr std::string_view source = "void f() { return; break; return; }";
        assert(count_rule(analyze_control(source), duplicate_rule) == 0);
    }
    {
        constexpr std::string_view source = "void f() { { return; return; } return; }";
        const auto findings = analyze_control(source);
        assert(count_rule(findings, duplicate_rule) == 1);
        assert(first_rule(findings, duplicate_rule)->offset == source.find("return;", source.find("return;") + 1));
    }
    {
        constexpr std::string_view source = "void f() { label: return; return; }";
        const auto findings = analyze_control(source);
        assert(count_rule(findings, duplicate_rule) == 1);
    }
}

