#include "cxlint.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <tuple>

namespace cx::lint {
namespace {
constexpr std::array rule_table{
    Rule{"cx.style.trailing-whitespace", "Remove trailing whitespace outside opaque tokens", true},
    Rule{"cx.style.final-newline", "End a complete source file with a newline", true},
    Rule{"cx.style.tabs-indent", "Report tab indentation", false},
    Rule{"cx.numeric.integer-division", "Integer literal division before floating conversion", false},
    Rule{"cx.numeric.literal-divide-by-zero", "Literal zero denominator", false},
    Rule{"cx.numeric.literal-remainder-by-zero", "Literal zero remainder divisor", false},
    Rule{"cx.control.empty-controlled-statement", "Suspicious empty controlled statement", false},
    Rule{"cx.control.duplicate-terminator", "Consecutive unconditional control transfers", false},
    Rule{"cx.modern.typedef-alias", "Simple typedef can use an alias declaration", false},
    Rule{"cx.modern.redundant-move-const", "Moving a const value keeps its const qualification", false},
    Rule{"cx.modern.literal-bool-comparison", "Comparison of a bool with a bool literal", false},
    Rule{"CXLINT-NOEXCEPT-THROW", "Throw escaping a nonthrowing function", false},
    Rule{"CXLINT_NODISCARD_CONTRACT", "Discarded result with an explicit result handling contract", false},
    Rule{"cx.local-reference-origin", "Reference or view returns storage from an ending local scope", false},
    Rule{"cx.ignored-result", "Compiler-confirmed ignored result", true},
    Rule{"cx.narrowing-conversion", "Typed conversion may change a value", false},
    Rule{"cx.impossible-comparison", "Compiler-confirmed impossible comparison", false},
    Rule{"cx.local-shadow", "Distinct semantic declaration hidden by another", false},
    Rule{"cx.uninitialized-local", "LowIR local read may occur before initialization", false},
    Rule{"cx.nullable-dereference", "LowIR pointer access may use a null address", false},
    Rule{"cx.optional.unchecked-value", "Direct optional value access without proven engagement", false},
    Rule{"cx.control.unreachable", "LowIR identifies unreachable source", false},
    Rule{"return-pointer-origin", "Returned pointer has explicit local-slot origin evidence", false},
    Rule{"cx.local-memory-outside-slot", "Explicit LowIR local memory access outside its slot", false},
    Rule{"cx.local-store-overwritten", "Explicit LowIR local store overwritten before read", false},
    Rule{"cx.use-after-move", "Compiler-confirmed use after move", false},
    Rule{"cx.dangling-reference-return", "Reference escapes storage that dies at return", false},
    Rule{"cx.redundant-move-temporary", "Explicit move of a compiler-confirmed temporary", false},
    Rule{"cx.discarded-owning-resource", "Compiler-confirmed owning resource is discarded", false}
};

std::string_view trim_selection(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool wildcard_match(std::string_view pattern, std::string_view value) {
    std::size_t p = 0, v = 0, star = std::string_view::npos, resume = 0;
    while (v < value.size()) {
        if (p < pattern.size() && (pattern[p] == value[v] || pattern[p] == '?')) {
            ++p;
            ++v;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resume = v;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            v = ++resume;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}
} // namespace

std::span<const Rule> rules() noexcept { return rule_table; }

bool selected(std::string_view id, std::string_view expression) {
    expression = trim_selection(expression);
    if (expression.empty()) return true;
    bool result = expression.front() == '-';
    while (!expression.empty()) {
        const auto comma = expression.find(',');
        auto item = trim_selection(expression.substr(0, comma));
        bool include = true;
        if (!item.empty() && item.front() == '-') {
            include = false;
            item.remove_prefix(1);
        }
        // Compiler warning IDs begin with -W. Enable those explicitly with +.
        if (!item.empty() && item.front() == '+') item.remove_prefix(1);
        if (!item.empty() && wildcard_match(item, id)) result = include;
        if (comma == std::string_view::npos) break;
        expression.remove_prefix(comma + 1);
    }
    return result;
}

std::vector<Finding> analyze(std::string_view source, std::string_view selection, bool safe_only) {
    auto lexical = lex(source);
    if (lexical.error) return {std::move(*lexical.error)};
    std::vector<Finding> findings;
    style_rules(source, lexical.tokens, findings);
    if (!safe_only) {
        arithmetic_rules(lexical.tokens, findings);
        control_rules(source, lexical.tokens, findings);
        local_rules(lexical.tokens, findings);
    }
    std::erase_if(findings, [&](const Finding& finding) {
        return !selected(finding.rule, selection) || (safe_only && !finding.edit);
    });
    std::stable_sort(findings.begin(), findings.end(), [](const Finding& a, const Finding& b) {
        return std::tie(a.offset, a.rule, a.length, a.message) <
               std::tie(b.offset, b.rule, b.length, b.message);
    });
    return findings;
}

std::string_view severity_name(Severity severity) noexcept {
    switch (severity) {
    case Severity::note: return "note";
    case Severity::warning: return "warning";
    case Severity::error: return "error";
    }
    return "error";
}

} // namespace cx::lint
