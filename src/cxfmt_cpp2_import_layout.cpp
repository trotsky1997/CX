// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp2_import_layout.hpp"
#include "cxfmt_owned_view.hpp"

#include <algorithm>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;

bool punctuation(const Token& t, std::string_view spelling) {
    return t.kind == Kind::punctuation && t.text == spelling;
}

bool comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}

bool listed_macro(std::string_view text, const Style& style) {
    for (const auto& configured : style.macros)
        if (borrow_format_bytes(configured) == text) return true;
    return false;
}

bool protected_token(const Token& t, const Style& style) {
    if (t.disabled || comment(t) || t.kind == Kind::directive ||
        t.kind == Kind::opaque || t.text.find('\n') != std::string_view::npos)
        return true;
    if (t.kind != Kind::word) return false;
    if (listed_macro(t.text, style))
        return true;
    if (!style.preserve_uppercase_macros) return false;
    bool upper = false;
    for (char c : t.text) {
        if (c >= 'A' && c <= 'Z') upper = true;
        else if (!(c >= '0' && c <= '9') && c != '_') return false;
    }
    return upper;
}

bool whitespace(std::string_view s) {
    return s.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

// Consume a dotted module name. Partition names use the same grammar.
bool dotted_name(const std::vector<Token>& t, Index& i, Index end) {
    if (i == end || t[i].kind != Kind::word) return false;
    ++i;
    while (i < end && punctuation(t[i], ".")) {
        if (i + 1 == end || t[i + 1].kind != Kind::word) return false;
        i += 2;
    }
    return true;
}

enum class Declaration { none, module, import };

// A declaration must occupy the remainder of its physical line, apart from
// trailing comments. Record only gaps outside header names and literals.
Declaration declaration(const Layout& layout, Index first, Index end,
                        const Style& style, std::vector<Index>& tight,
                        std::vector<Index>& spaced) {
    const auto& t = layout.document.tokens;
    Index i = first;
    while (end > first && comment(t[end - 1])) --end;
    if (i == end) return Declaration::none;
    if (t[i].kind == Kind::word && t[i].text == "export") {
        ++i;
        if (i == end) return Declaration::none;
        spaced.push_back(i);
    }
    Declaration kind = Declaration::none;
    if (t[i].kind == Kind::word && t[i].text == "module") kind = Declaration::module;
    else if (t[i].kind == Kind::word && t[i].text == "import") kind = Declaration::import;
    else return Declaration::none;
    ++i;
    if (i == end) return Declaration::none;

    if (kind == Declaration::module && punctuation(t[i], ";")) {
        tight.push_back(i); // Global module fragment.
    } else {
        spaced.push_back(i);
        if (kind == Declaration::import && t[i].kind == Kind::literal) {
            // Keep the complete header spelling source-owned.
            if (t[i].text.size() < 2 || t[i].text.front() != '"' ||
                t[i].text.back() != '"') return Declaration::none;
            ++i;
        } else if (kind == Declaration::import && punctuation(t[i], "<")) {
            ++i;
            const Index start = i;
            while (i < end && !punctuation(t[i], ">")) {
                if (comment(t[i]) || t[i].kind == Kind::directive || t[i].disabled)
                    return Declaration::none;
                ++i;
            }
            if (i == start || i == end) return Declaration::none;
            ++i;
        } else {
            if (punctuation(t[i], ":")) {
                tight.push_back(i++);
                if (i == end) return Declaration::none;
                tight.push_back(i);
            }
            const Index start = i;
            if (!dotted_name(t, i, end)) return Declaration::none;
            for (Index j = start + 1; j < i; ++j) tight.push_back(j);
            if (i < end && punctuation(t[i], ":")) {
                tight.push_back(i++);
                const Index partition = i;
                if (!dotted_name(t, i, end)) return Declaration::none;
                for (Index j = partition; j < i; ++j) tight.push_back(j);
            }
        }
        if (i == end || !punctuation(t[i], ";")) return Declaration::none;
        tight.push_back(i);
    }
    if (i + 1 != end) return Declaration::none;
    for (Index j = first; j < end; ++j) {
        // Uppercase names inside an otherwise valid declaration may be module
        // names. Preserve configured macro spellings and their surrounding text.
        if (t[j].disabled || comment(t[j]) || t[j].kind == Kind::directive ||
            t[j].kind == Kind::opaque || t[j].text.find('\n') != std::string_view::npos)
            return Declaration::none;
        if (t[j].kind == Kind::word &&
            listed_macro(t[j].text, style))
            return Declaration::none;
    }
    return kind;
}
} // namespace

void format_cpp2_import_gaps(Layout& layout, const Style& style,
                            std::string_view newline) {
    const auto& t = layout.document.tokens;
    if (layout.gaps.size() != t.size() + 1 || t.empty()) return;

    // Only an export block contributes an eligible scope. Other braces hide
    // declarations, including those in function bodies and class definitions.
    std::vector<bool> scopes;
    Declaration previous = Declaration::none;
    Index previous_end = 0;
    Index previous_depth = 0;
    for (Index first = 0; first < t.size();) {
        Index end = first + 1;
        while (end < t.size() && layout.gaps[end].find('\n') == std::string::npos)
            ++end;
        const bool eligible = scopes.empty() || scopes.back();
        std::vector<Index> tight, spaced;
        Declaration current = Declaration::none;
        if (eligible && !t[first].disabled)
            current = declaration(layout, first, end, style, tight, spaced);
        if (current != Declaration::none) {
            for (Index i : tight)
                if (whitespace(borrow_format_bytes(layout.gaps[i]))) layout.gaps[i].clear();
            for (Index i : spaced)
                if (whitespace(borrow_format_bytes(layout.gaps[i]))) layout.gaps[i] = " ";

            // Separate a module declaration from the following import group.
            // Keep existing blank lines and indentation. Comments, directives
            // and disabled tokens break groups.
            if (previous == Declaration::module && current == Declaration::import &&
                previous_end == first && previous_depth == scopes.size() &&
                !t[first - 1].disabled && !newline.empty()) {
                auto& gap = layout.gaps[first];
                const auto lf = gap.find('\n');
                if (whitespace(borrow_format_bytes(gap)) && lf != std::string::npos &&
                    gap.find('\n', lf + 1) == std::string::npos) {
                    const auto last = gap.rfind('\n');
                    gap = own_format_bytes(newline) + own_format_bytes(newline) + gap.substr(last + 1);
                }
            }
        }

        // Track braces in source order, including on unrecognized lines.
        // A directive or an opaque token cannot establish an export scope.
        for (Index i = first; i < end; ++i) {
            if (comment(t[i]) || t[i].kind == Kind::literal ||
                t[i].kind == Kind::directive || t[i].kind == Kind::opaque)
                continue;
            if (punctuation(t[i], "{")) {
                const bool export_block = (scopes.empty() || scopes.back()) &&
                    i > first && i == first + 1 && t[first].kind == Kind::word &&
                    t[first].text == "export" && !t[first].disabled && !t[i].disabled;
                scopes.push_back(export_block);
            } else if (punctuation(t[i], "}") && !scopes.empty()) {
                scopes.pop_back();
            }
        }
        previous = current;
        previous_end = end;
        previous_depth = scopes.size();
        first = end;
    }
}
} // namespace cx::fmt::detail
