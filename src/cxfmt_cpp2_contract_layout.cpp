// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp2_contract_layout.hpp"
#include "cxfmt_owned_view.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;

bool word(const Token& t) { return t.kind == Kind::word; }

bool punct(const Token& t, std::string_view s) {
    return t.kind == Kind::punctuation && t.text == s;
}

bool multiline(std::string_view s) {
    return s.find_first_of("\r\n") != std::string_view::npos;
}

bool horizontal(std::string_view s) {
    return s.find_first_not_of(" \t") == std::string_view::npos;
}

bool macro(const Token& t, const Style& style) {
    if (!word(t)) return false;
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

struct Change {
    Index index;
    std::string_view value;
};

// Recognize a deliberately small declaration grammar. Changes are committed
// only after the entire physical line has been recognized.
class Contracts {
    const std::vector<Token>& t;
    Index i;
    const Index end;
    std::vector<Change> changes;

    bool at(std::string_view s) const { return i < end && punct(t[i], s); }
    bool named() const { return i < end && word(t[i]); }
    void gap(Index index, std::string_view value) { changes.push_back({index, value}); }

    bool type() {
        if (!named()) return false;
        ++i;
        while (at("::")) {
            ++i;
            if (!named()) return false;
            ++i;
        }
        return true;
    }

    bool mode() const {
        if (!named()) return false;
        const auto s = t[i].text;
        return s == "in" || s == "inout" || s == "out" || s == "move" ||
               s == "copy" || s == "forward";
    }

    bool parameters() {
        if (!at("(")) return false;
        ++i;
        if (at(")")) { ++i; return true; }
        for (;;) {
            if (mode()) ++i;
            if (!named()) return false;
            ++i;
            if (!at(":")) return false;
            ++i;
            if (!type()) return false;
            if (at(")")) { ++i; return true; }
            if (!at(",")) return false;
            ++i;
        }
    }

    bool condition() {
        if (!at("(")) return false;
        gap(i++, "");
        if (i == end || at(")")) return false;
        gap(i, "");
        std::vector<char> closers{')'};
        while (i < end) {
            if (at("(") || at("[")) {
                closers.push_back(at("(") ? ')' : ']');
            } else if (at(")") || at("]")) {
                const char close = at(")") ? ')' : ']';
                if (closers.empty() || closers.back() != close) return false;
                closers.pop_back();
                if (closers.empty()) {
                    gap(i++, "");
                    return true;
                }
            } else if (at("{") || at("}") || at(";")) {
                return false;
            }
            ++i;
        }
        return false;
    }

    bool contract(bool post) {
        gap(i++, " ");
        if (at("<")) {
            if (!post) return false;
            gap(i++, "");
            if (!named()) return false;
            gap(i++, "");
            if (!at(">")) return false;
            gap(i++, "");
        }
        return condition();
    }

public:
    Contracts(const std::vector<Token>& tokens, Index first, Index last)
        : t(tokens), i(first), end(last) {}

    bool parse() {
        if (!named()) return false;
        ++i;
        if (!at(":")) return false;
        ++i;
        if (!parameters()) return false;
        if (at("->")) {
            ++i;
            if (!type()) return false;
        }
        bool seen_pre = false, seen_post = false;
        while (named() && (t[i].text == "pre" || t[i].text == "post")) {
            const bool post = t[i].text == "post";
            if (post ? seen_post : (seen_pre || seen_post)) return false;
            if (post) seen_post = true;
            else seen_pre = true;
            if (!contract(post)) return false;
        }
        if (changes.empty()) return false;
        if (at(";")) {
            gap(i++, "");
            return i == end;
        }
        if (!at("=")) return false;
        gap(i++, " ");
        if (i == end) return false;
        gap(i, " ");
        if (at("{")) return i + 1 == end;
        if (!(word(t[i]) || t[i].kind == Kind::number || t[i].kind == Kind::literal))
            return false;
        ++i;
        if (!at(";")) return false;
        gap(i++, "");
        return i == end;
    }

    void apply(Layout& layout) const {
        for (const auto& change : changes) {
            if (!horizontal(borrow_format_bytes(layout.gaps[change.index]))) return;
        }
        for (const auto& change : changes)
            layout.gaps[change.index] = own_format_bytes(change.value);
    }
};
} // namespace

void layout_cpp2_contracts(Layout& layout, const Style& style) {
    const auto& t = layout.document.tokens;
    if (layout.gaps.size() != t.size() + 1) return;
    for (Index first = 0; first < t.size();) {
        Index end = first + 1;
        while (end < t.size() && !multiline(borrow_format_bytes(layout.gaps[end]))) ++end;
        bool protected_line = false;
        for (Index j = first; j < end; ++j) {
            const auto& token = t[j];
            if (token.disabled || token.kind == Kind::line_comment ||
                token.kind == Kind::block_comment || token.kind == Kind::directive ||
                token.kind == Kind::opaque || multiline(token.text) || macro(token, style)) {
                protected_line = true;
                break;
            }
        }
        if (!protected_line) {
            Contracts contracts(t, first, end);
            if (contracts.parse()) contracts.apply(layout);
        }
        first = end;
    }
}
} // namespace cx::fmt::detail
