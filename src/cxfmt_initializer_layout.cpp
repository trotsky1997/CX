// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_initializer_layout.hpp"
#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <limits>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;
constexpr Index none = std::numeric_limits<Index>::max();
constexpr Index max_list_tokens = 2048;
constexpr unsigned max_nesting = 32;

bool is(const Token& t, std::string_view s) { return t.text == s; }
bool punct(const Token& t, std::string_view s) {
    return t.kind == Kind::punctuation && is(t, s);
}
bool comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}
bool among(std::string_view s, std::initializer_list<std::string_view> values) {
    return std::find(values.begin(), values.end(), s) != values.end();
}
bool open(const Token& t) {
    return t.kind == Kind::punctuation && among(t.text, {"{", "(", "["});
}
bool close(const Token& t) {
    return t.kind == Kind::punctuation && among(t.text, {"}", ")", "]"});
}
bool matches(const Token& a, const Token& b) {
    return (is(a, "{") && is(b, "}")) || (is(a, "(") && is(b, ")")) ||
           (is(a, "[") && is(b, "]"));
}
struct Groups {
    std::vector<Index> mate, parent;
    explicit Groups(const std::vector<Token>& t) : mate(t.size(), none), parent(t.size(), none) {
        std::vector<Index> stack;
        for (Index i = 0; i < t.size(); ++i) {
            parent[i] = stack.empty() ? none : stack.back();
            if (open(t[i])) stack.push_back(i);
            else if (close(t[i])) {
                if (!stack.empty() && matches(t[stack.back()], t[i])) {
                    mate[i] = stack.back();
                    mate[stack.back()] = i;
                    stack.pop_back();
                } else stack.clear();
            }
        }
    }
};
Index previous(const std::vector<Token>& t, Index i) {
    while (i) {
        --i;
        if (!comment(t[i])) return i;
    }
    return none;
}
// Recognize common expression and declaration contexts conservatively.
// Parenthesized control statements and function bodies do not qualify.
bool initializer_start(const std::vector<Token>& t, const Groups& g, Index i,
                       const std::vector<bool>& accepted) {
    const Index p = previous(t, i);
    if (p == none) return false;
    if (among(t[p].text, {"=", "return", "co_return"})) return true;
    if (g.parent[i] != none && accepted[g.parent[i]] &&
        (among(t[p].text, {"{", ","}))) return true;
    if (t[p].kind != Kind::word && !punct(t[p], "]")) return false;
    if (among(t[p].text, {"else", "do", "try", "const", "volatile", "noexcept"})) return false;
    // Reject type/namespace definitions and control constructs in the current
    // declaration prefix. Stop at a statement or enclosing group boundary.
    Index j = p;
    for (unsigned n = 0; n < 64 && j != none; ++n) {
        if (among(t[j].text, {"class", "struct", "union", "enum", "namespace", "if", "for", "while", "switch", "catch", "try", "else", "do", "requires"}) || t[j].kind == Kind::directive) return false;
        if (among(t[j].text, {";", "{", "}", "=", ",", "(", "return", "co_return"})) break;
        if (close(t[j])) {
            if (g.mate[j] == none) return false;
            j = g.mate[j];
        }
        j = previous(t, j);
    }
    return true;
}
unsigned source_indent(std::string_view source, Index offset, const Style& style) {
    if (offset > source.size()) return 0;
    const auto pos = offset ? source.rfind('\n', offset - 1) : std::string_view::npos;
    Index i = pos == std::string_view::npos ? 0 : pos + 1;
    unsigned columns = 0;
    const unsigned width = style.indent_width ? style.indent_width : 1u;
    while (i < offset && (source[i] == ' ' || source[i] == '\t')) {
        columns += source[i] == '\t' ? width - columns % width : 1;
        ++i;
    }
    return columns / width;
}
bool original_break(std::string_view source, const std::vector<Token>& t, Index i) {
    if (!i || t[i].begin < t[i-1].end || t[i].begin > source.size()) return false;
    return source.substr(t[i-1].end, t[i].begin - t[i-1].end).find('\n') != std::string_view::npos;
}
std::string line(std::string_view newline, const Style& style, unsigned depth) {
    auto s = own_format_bytes(newline);
    s += indentation(style, depth);
    return s;
}
// Count the currently laid out bytes from the beginning of the line. Stop
// once the limit is exceeded, so long lines do not require a full scan.
bool exceeds_limit(const Layout& layout, Index begin, Index end, unsigned limit) {
    if (!limit) return false;
    const auto& t = layout.document.tokens;
    Index column = 0;
    Index j = begin;
    while (j && column <= limit) {
        const auto& gap = layout.gaps[j];
        const auto nl = gap.rfind('\n');
        if (nl != std::string::npos) {
            column += gap.size() - nl - 1;
            break;
        }
        column += gap.size() + t[j-1].text.size();
        --j;
    }
    for (j = begin; j <= end && column <= limit; ++j) {
        if (j != begin) {
            const auto& gap = layout.gaps[j];
            if (gap.find('\n') != std::string::npos) return true;
            column += gap.size();
        }
        const auto text = t[j].text;
        if (text.find('\n') != std::string_view::npos) return true;
        column += text.size();
    }
    return column > limit;
}
} // namespace

void layout_initializers(Layout& layout, std::string_view source,
                         const Style& style, std::string_view newline) {
    const auto& t = layout.document.tokens;
    if (layout.gaps.size() != t.size() + 1) return;
    const Groups groups(t);
    std::vector<bool> accepted(t.size(), false);
    std::vector<unsigned> levels(t.size(), 0), base(t.size(), 0);
    for (Index i = 0; i < t.size(); ++i) {
        if (!punct(t[i], "{")) continue;
        const Index end = groups.mate[i];
        if (end == none || end <= i || end - i > max_list_tokens) continue;
        const Index parent = groups.parent[i];
        const unsigned level = parent != none && accepted[parent] ? levels[parent] + 1 : 0;
        if (level >= max_nesting || !initializer_start(t, groups, i, accepted)) continue;
        // A directive, format-off region or opaque token makes the entire
        // list ineligible. In particular, never rewrite directive bytes.
        bool protected_list = false;
        bool multiline = false;
        for (Index j = i; j <= end; ++j) {
            if (t[j].disabled || t[j].kind == Kind::directive || t[j].kind == Kind::opaque) {
                protected_list = true;
                break;
            }
            if (j != i && (original_break(source, t, j) ||
                layout.gaps[j].find('\n') != std::string::npos ||
                t[j-1].kind == Kind::line_comment)) multiline = true;
        }
        if (protected_list) continue;
        accepted[i] = true;
        levels[i] = level;
        base[i] = parent != none && accepted[parent] ? base[parent] + 1 :
                  source_indent(source, t[i].begin, style);
        // Empty lists stay compact, except where comments require a line.
        if (end == i + 1) {
            layout.gaps[end].clear();
            continue;
        }
        multiline = multiline || exceeds_limit(layout, i, end, style.column_limit);
        // Keep a direct array initializer (values[]{1, 2}) compact.
        // The copy-list form (values[] = { 1, 2 }) retains its padding.
        const auto prev = previous(t, i);
        const bool direct_array = prev != none && punct(t[prev], "]") &&
                                  groups.mate[prev] != none && groups.mate[prev] > 0 &&
                                  t[groups.mate[prev] - 1].kind == Kind::word;
        const unsigned inner = base[i] + 1;
        if (multiline) layout.gaps[i+1] = line(newline, style, inner);
        else layout.gaps[i+1] = direct_array ? "" : " ";
        // Inspect only commas at this list's level. Balanced subexpressions
        // and nested lists retain their own spacing until their own pass.
        for (Index j = i + 1; j < end; ++j) {
            if (open(t[j])) {
                const Index mate = groups.mate[j];
                if (mate == none || mate >= end) break;
                j = mate;
                continue;
            }
            if (punct(t[j], ",") && j + 1 < end) {
                if (comment(t[j+1]) && !original_break(source, t, j+1))
                    layout.gaps[j+1] = " ";
                else layout.gaps[j+1] = multiline ? line(newline, style, inner) : " ";
            } else if (comment(t[j]) && j + 1 < end) {
                if (t[j].kind == Kind::line_comment || original_break(source, t, j+1))
                    layout.gaps[j+1] = line(newline, style, inner);
                else if (multiline && j > i+1 && punct(t[j-1], ","))
                    layout.gaps[j+1] = line(newline, style, inner);
            }
        }
        if (t[end-1].kind == Kind::line_comment || multiline)
            layout.gaps[end] = line(newline, style, base[i]);
        else layout.gaps[end] = direct_array ? "" : " ";
    }
}
} // namespace cx::fmt::detail
