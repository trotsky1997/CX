// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp29_requires_groups.hpp"
#include <algorithm>
#include "cxfmt_ascii.hpp"
#include "cxfmt_owned_view.hpp"
#include <string>
#include <vector>

namespace cx::fmt::detail {
namespace {
bool comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}
bool barrier(const Token& t) {
    return t.disabled || t.kind == Kind::directive || t.kind == Kind::opaque;
}
bool space_only(const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return formatter_ascii_space(c); });
}
bool uppercase_macro(std::string_view s, const Style& style) {
    for (const auto& configured : style.macros)
        if (borrow_format_bytes(configured) == s) return true;
    if (!style.preserve_uppercase_macros || s.empty()) return false;
    bool letter = false;
    for (unsigned char c : s) {
        if (formatter_ascii_lower(c)) return false;
        if (formatter_ascii_upper(c)) letter = true;
        if (!formatter_ascii_alnum(c) && c != '_') return false;
    }
    return letter;
}

class RequiresLayout {
    Layout& l;
    const Style& style;
    std::string_view nl;
    const std::vector<Token>& t;
    const std::size_t n;
    std::vector<std::size_t> mate;
    std::vector<bool> macro;

    std::size_t next(std::size_t i) const {
        while (i < n && comment(t[i])) ++i;
        return i;
    }
    std::size_t prev(std::size_t i) const {
        while (i > 0) {
            --i;
            if (!comment(t[i])) return i;
        }
        return n;
    }
    bool is(std::size_t i, std::string_view s) const {
        return i < n && t[i].text == s;
    }
    bool punctuation(std::size_t i, std::string_view s) const {
        return i < n && t[i].kind == Kind::punctuation && is(i, s);
    }
    // Never replace token text, disabled regions, or directive boundaries.
    void gap(std::size_t i, const std::string& value) {
        if (i == 0 || i >= n || barrier(t[i-1]) || barrier(t[i]) || comment(t[i]) ||
            !space_only(l.gaps[i])) return;
        if (t[i-1].kind == Kind::line_comment && value.find_first_of("\r\n") == std::string::npos) return;
        l.gaps[i] = value;
    }
    unsigned line_indent(std::size_t i) const {
        // Read the current layout so groups inside a newly broken body use
        // the indentation already assigned by their enclosing group.
        unsigned width = 0;
        bool leading = true;
        auto scan = [&](std::string_view s) {
            for (char c : s) {
                if (c == '\n' || c == '\r') { width = 0; leading = true; }
                else if (leading && c == ' ') ++width;
                else if (leading && c == '\t') width += style.indent_width ? style.indent_width : 1;
                else leading = false;
            }
        };
        for (std::size_t k = 0; k <= i && k < n; ++k) {
            scan(borrow_format_bytes(l.gaps[k]));
            if (k < i) scan(t[k].text);
        }
        return width;
    }
    std::string line(unsigned width) const {
        std::string s = own_format_bytes(nl);
        unsigned unit = style.indent_width ? style.indent_width : 1;
        if (style.use_tabs) {
            s.append(width / unit, '\t');
            s.append(width % unit, ' ');
        } else s.append(width, ' ');
        return s;
    }
    // Find the beginning of the current declaration at its lexical level.
    // A constraint may already be on a continuation line. Its own line
    // indentation would then add another continuation on every formatting pass.
    std::size_t declaration_start(std::size_t i) const {
        std::size_t start = i;
        while (i > 0) {
            const auto p = prev(i);
            if (p == n || barrier(t[p]) || punctuation(p, ";") || punctuation(p, "{") ||
                punctuation(p, "}")) break;
            if ((punctuation(p, ")") || punctuation(p, "]")) && mate[p] < p) {
                start = mate[p];
                i = mate[p];
            } else {
                start = p;
                i = p;
            }
        }
        return start;
    }
    void match() {
        std::vector<std::size_t> stack;
        for (std::size_t i = 0; i < n; ++i) {
            if (barrier(t[i])) { stack.clear(); continue; }
            if (t[i].kind != Kind::punctuation) continue;
            if (is(i, "(") || is(i, "[") || is(i, "{")) stack.push_back(i);
            else if (is(i, ")") || is(i, "]") || is(i, "}")) {
                if (stack.empty()) continue;
                auto j = stack.back();
                if ((is(j, "(") && is(i, ")")) || (is(j, "[") && is(i, "]")) ||
                    (is(j, "{") && is(i, "}"))) {
                    stack.pop_back(); mate[i] = j; mate[j] = i;
                } else stack.clear();
            }
        }
        // Also protect legacy token streams containing separate macro tokens.
        for (std::size_t i = 0; i < n; ++i) {
            if (t[i].kind != Kind::word || !uppercase_macro(t[i].text, style)) continue;
            auto j = next(i + 1);
            if (punctuation(j, "(") && mate[j] < n) {
                for (auto k = i; k <= mate[j]; ++k) macro[k] = true;
                i = mate[j];
            }
        }
    }
    bool expression_context(std::size_t i) const {
        auto p = prev(i);
        if (p == n) return false;
        return is(p, "=") || is(p, "return") || is(p, "co_return") || is(p, "&&") ||
               is(p, "||") || is(p, "!") || is(p, "(") || is(p, ":") || is(p, "?") ||
               is(p, "requires") || is(p, "[") || is(p, ",");
    }
    void body(std::size_t open, std::size_t close, unsigned base) {
        if (!style.break_blocks || next(open + 1) == close) return;
        unsigned inner = base + style.indent_width;
        gap(open + 1, line(inner));
        for (auto j = open + 1; j < close; ++j) {
            if (barrier(t[j])) return;
            if ((punctuation(j, "(") || punctuation(j, "[") || punctuation(j, "{")) && mate[j] < close) {
                j = mate[j];
                continue;
            }
            if (punctuation(j, ";") && j + 1 < close) gap(j + 1, line(inner));
        }
        gap(close, line(base));
    }
public:
    RequiresLayout(Layout& layout, const Style& s, std::string_view newline)
        : l(layout), style(s), nl(newline), t(layout.document.tokens), n(t.size()),
          mate(n, n), macro(n, false) {}
    void run() {
        if (l.gaps.size() != n + 1) return;
        match();
        std::vector<std::size_t> expression_ends;
        for (std::size_t i = 0; i < n; ++i) {
            while (!expression_ends.empty() && i >= expression_ends.back()) expression_ends.pop_back();
            if (!is(i, "requires") || t[i].kind != Kind::word || barrier(t[i]) || macro[i]) continue;
            auto j = next(i + 1);
            auto open = j;
            bool params = punctuation(j, "(") && mate[j] < n;
            if (params) open = next(mate[j] + 1);
            bool expr = punctuation(open, "{") && mate[open] < n &&
                        (!params || expression_context(i));
            if (expr) {
                auto close = mate[open];
                bool safe = true;
                for (auto k = i; k <= close; ++k) {
                    if (barrier(t[k])) { safe = false; break; }
                }
                if (!safe) continue;
                // Capture the containing line after enclosing groups have been
                // laid out. Reuse this base for both boundaries of the body,
                // including when the opening brace was originally inline.
                const unsigned base = line_indent(i);
                if (params) gap(j, " ");
                gap(open, " ");
                body(open, close, base);
                expression_ends.push_back(close);
            } else if (expression_ends.empty()) {
                auto p = prev(i);
                // Leave incomplete and ambiguous forms untouched.
                if (j >= n || barrier(t[j]) || is(j, ";") || is(j, "{")) continue;
                if (p != n && !is(p, ";") && !is(p, "{") && !is(p, "}")) {
                    if (style.break_blocks) {
                        const auto start = declaration_start(i);
                        gap(i, line(line_indent(start) + style.continuation_indent));
                    } else gap(i, " ");
                }
                if (j == i + 1) gap(j, " ");
            }
        }
    }
};
} // namespace

void layout_cpp29_requires_groups(Layout& layout, std::string_view source,
                                  const Style& style, std::string_view newline) {
    // Token views and source offsets stay owned by the caller.
    (void)source;
    RequiresLayout(layout, style, newline).run();
}
} // namespace cx::fmt::detail
