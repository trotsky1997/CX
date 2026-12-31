// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp_contract_layout.hpp"

#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <limits>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;
constexpr Index none = std::numeric_limits<Index>::max();

bool punct(const Token& t, std::string_view spelling) {
    return t.kind == Kind::punctuation && t.text == spelling;
}
bool word(const Token& t, std::string_view spelling) {
    return t.kind == Kind::word && t.text == spelling;
}
bool contains_line(std::string_view s) {
    return s.find_first_of("\r\n") != std::string_view::npos;
}
bool comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}
bool barrier(const Token& t) {
    return t.disabled || comment(t) || t.kind == Kind::directive || t.kind == Kind::opaque;
}
bool one_of(std::string_view s, std::initializer_list<std::string_view> choices) {
    return std::find(choices.begin(), choices.end(), s) != choices.end();
}
bool macro(const Token& t, const Style& style) {
    if (t.kind != Kind::word) return false;
    for (const auto& configured : style.macros)
        if (borrow_format_bytes(configured) == t.text) return true;
    if (!style.preserve_uppercase_macros) return false;
    bool upper = false;
    for (char c : t.text) {
        if (c >= 'a' && c <= 'z') return false;
        if (c >= 'A' && c <= 'Z') upper = true;
        else if (!(c >= '0' && c <= '9') && c != '_') return false;
    }
    return upper;
}

// Match punctuation only. Literals, comments and directives may contain delimiters.
struct Delimiters {
    const std::vector<Token>& t;
    std::vector<Index> mate;
    explicit Delimiters(const std::vector<Token>& tokens) : t(tokens), mate(tokens.size(), none) {
        std::vector<Index> stack;
        for (Index i = 0; i < t.size(); ++i) {
            if (t[i].disabled || t[i].kind == Kind::directive || t[i].kind == Kind::opaque) {
                stack.clear();
                continue;
            }
            if (t[i].kind != Kind::punctuation) continue;
            const auto s = t[i].text;
            if (one_of(s, {"(", "[", "{"})) stack.push_back(i);
            else if (one_of(s, {")", "]", "}"})) {
                if (stack.empty()) continue;
                const auto p = stack.back();
                const auto a = t[p].text;
                if ((a == "(" && s == ")") || (a == "[" && s == "]") ||
                    (a == "{" && s == "}")) {
                    mate[p] = i;
                    mate[i] = p;
                    stack.pop_back();
                } else stack.clear();
            }
        }
    }
};

struct Contracts {
    Layout& layout;
    std::string_view source;
    const Style& style;
    std::string_view newline;
    const std::vector<Token>& t;
    const Delimiters links;

    bool at(Index i, std::string_view s) const {
        return i < t.size() && punct(t[i], s);
    }
    bool named(Index i, std::string_view s) const {
        return i < t.size() && word(t[i], s);
    }
    std::string_view original_gap(Index i) const {
        const auto begin = i ? t[i-1].end : 0;
        const auto end = i < t.size() ? t[i].begin : source.size();
        return source.substr(begin, end - begin);
    }
    void space(Index i, std::string_view value) {
        if (i >= t.size() || t[i].disabled || (i && t[i-1].disabled)) return;
        if (barrier(t[i]) || (i && barrier(t[i-1]))) return;
        if (!contains_line(original_gap(i)) && !contains_line(borrow_format_bytes(layout.gaps[i])))
            layout.gaps[i] = own_format_bytes(value);
    }
    // Read the line indentation from the layout, including changes made by
    // earlier passes. Ignore columns occupied by tokens on the same line.
    unsigned layout_depth(Index i) const {
        const unsigned width = style.indent_width ? style.indent_width : 1;
        unsigned columns = 0;
        bool leading = true;
        const auto consume = [&](std::string_view s) {
            for (char c : s) {
                if (c == '\n' || c == '\r') {
                    columns = 0;
                    leading = true;
                } else if (leading && c == '\t') {
                    columns += width - columns % width;
                } else if (leading && c == ' ') {
                    ++columns;
                } else {
                    leading = false;
                }
            }
        };
        for (Index p = 0; p <= i; ++p) {
            consume(borrow_format_bytes(layout.gaps[p]));
            if (p < i) consume(t[p].text);
        }
        return columns / width;
    }
    std::string line_indent(unsigned depth) const {
        return own_format_bytes(newline) + indentation(style, depth);
    }
    std::string predicate_indent(unsigned depth) const {
        // A broken clause gets one indentation level plus the continuation
        // offset. Existing multiline clauses retain the same convention when
        // block breaking is enabled. Keep the offset in spaces with tabs.
        const unsigned base = depth + (style.break_blocks ? 1u : 0u);
        return own_format_bytes(newline) + indentation(style, base) +
               std::string(style.continuation_indent, ' ');
    }
    bool safe_line_gap(Index i, const std::string& value) {
        if (i >= t.size() || barrier(t[i]) || (i && barrier(t[i-1]))) return false;
        if (!contains_line(original_gap(i)) && !contains_line(borrow_format_bytes(layout.gaps[i]))) return false;
        layout.gaps[i] = value;
        return true;
    }
    // Skip a balanced attribute sequence immediately after a contract keyword.
    Index attributes(Index i) const {
        while (at(i, "[")) {
            const Index close = links.mate[i];
            if (close == none || close <= i) return none;
            i = close + 1;
        }
        return i;
    }
    Index condition_open(Index keyword) const {
        const Index i = attributes(keyword + 1);
        return i != none && at(i, "(") && links.mate[i] != none ? i : none;
    }
    bool has_condition(Index open) const {
        const Index close = links.mate[open];
        if (close == none || close <= open + 1) return false;
        for (Index i = open + 1; i < close; ++i)
            if (t[i].disabled || t[i].kind == Kind::directive || t[i].kind == Kind::opaque)
                return false;
        return true;
    }
    bool long_line(Index keyword, Index close) const {
        Index begin = t[keyword].begin;
        while (begin && source[begin-1] != '\n' && source[begin-1] != '\r') --begin;
        Index end = t[close].end;
        while (end < source.size() && source[end] != '\n' && source[end] != '\r') ++end;
        return style.column_limit && end - begin > style.column_limit;
    }
    // Format only the boundaries of the predicate. Its expression remains owned
    // by the ordinary C++ formatter, including nested calls and literals.
    void clause(Index keyword, Index open) {
        const Index close = links.mate[open];
        if (!has_condition(open)) return;
        const unsigned depth = layout_depth(keyword);
        if (open == keyword + 1) space(open, " ");
        const bool multi = contains_line(source.substr(t[open].end, t[close].begin - t[open].end)) ||
                           [&] {
                               for (Index i = open + 1; i <= close; ++i)
                                   if (contains_line(borrow_format_bytes(layout.gaps[i]))) return true;
                               return false;
                           }();
        if (multi || (style.break_blocks && long_line(keyword, close))) {
            const Index first = open + 1;
            const auto continuation = predicate_indent(depth);
            const auto closing = line_indent(depth);
            if (!multi && style.break_blocks && !barrier(t[first]) && !barrier(t[close]) &&
                !barrier(t[close-1]) && !barrier(t[open])) {
                layout.gaps[first] = continuation;
                layout.gaps[close] = closing;
            } else {
                for (Index i = first; i < close; ++i)
                    safe_line_gap(i, continuation);
                safe_line_gap(close, closing);
            }
        } else {
            space(open + 1, "");
            space(close, "");
        }
        if (named(keyword, "post") && open + 3 < close &&
            t[open+1].kind == Kind::word && at(open+2, ":")) {
            space(open+2, "");
            space(open+3, " ");
        }
    }
    // Recognize a function declarator followed by a contract. Walk backwards
    // through common declarator suffixes without crossing a statement boundary.
    bool declaration_before(Index keyword) const {
        Index p = keyword;
        while (p) {
            --p;
            if (comment(t[p])) continue;
            if (barrier(t[p])) return false;
            if (t[p].kind == Kind::word && one_of(t[p].text,
                {"const", "volatile", "noexcept", "override", "final", "mutable", "constexpr", "&", "&&"}))
                continue;
            if (at(p, "&") || at(p, "&&")) continue;
            if (at(p, ")") && links.mate[p] != none) {
                const Index open = links.mate[p];
                if (!open) return false;
                Index name = open - 1;
                while (name && comment(t[name])) --name;
                if (named(name, "noexcept") || named(name, "throw")) {
                    p = name;
                    continue;
                }
                if (t[name].kind != Kind::word || one_of(t[name].text,
                    {"if", "while", "for", "switch", "catch", "return", "sizeof", "decltype", "requires", "contract_assert"}))
                    return false;
                if (name && (at(name-1, ".") || at(name-1, "->"))) return false;
                return !macro(t[name], style);
            }
            return false;
        }
        return false;
    }
    bool assertion_before(Index i) const {
        if (!i) return false;
        Index p = i - 1;
        while (comment(t[p]) && p) --p;
        return at(p, "{") || at(p, ";") || at(p, "}");
    }
    void run() {
        for (Index i = 0; i < t.size(); ++i) {
            if (barrier(t[i])) continue;
            const bool pre = named(i, "pre"), post = named(i, "post");
            const bool assertion = named(i, "contract_assert");
            if (!(pre || post || assertion)) continue;
            if (assertion ? !assertion_before(i) : !declaration_before(i)) continue;
            const Index open = condition_open(i);
            if (open == none || !has_condition(open)) continue;
            const Index close = links.mate[open];
            if (assertion && !at(close + 1, ";")) continue;
            if (!assertion && close + 1 < t.size() &&
                !(at(close+1, "{") || at(close+1, ";") || at(close+1, "=") ||
                  named(close+1, "pre") || named(close+1, "post") || comment(t[close+1])))
                continue;
            clause(i, open);
            if (!assertion && contains_line(original_gap(i)))
                safe_line_gap(i, line_indent(layout_depth(i)));
            i = close;
        }
    }
};
} // namespace

void layout_cpp_contracts(Layout& layout, std::string_view source,
                          const Style& style, std::string_view newline) {
    const auto& tokens = layout.document.tokens;
    if (layout.gaps.size() != tokens.size() + 1) return;
    Index end = 0;
    for (const auto& t : tokens) {
        if (t.begin < end || t.end < t.begin || t.end > source.size()) return;
        end = t.end;
    }
    Contracts{layout, source, style, newline, tokens, Delimiters(tokens)}.run();
}
} // namespace cx::fmt::detail
