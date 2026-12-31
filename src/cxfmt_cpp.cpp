// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include "cxfmt_joined_operator.hpp"
#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;
constexpr Index none = std::numeric_limits<Index>::max();

bool comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}
bool word(const Token& t) {
    return t.kind == Kind::word || t.kind == Kind::number || t.kind == Kind::literal;
}
bool opening(std::string_view s) { return s == "(" || s == "[" || s == "{"; }
bool closing(std::string_view s) { return s == ")" || s == "]" || s == "}"; }
bool pair_of(std::string_view a, std::string_view b) {
    return (a == "(" && b == ")") || (a == "[" && b == "]") || (a == "{" && b == "}");
}
bool one_of(std::string_view s, std::initializer_list<std::string_view> values) {
    return std::find(values.begin(), values.end(), s) != values.end();
}

// Delimiter links let recognizers inspect one syntactic level at a time.
struct Links {
    std::vector<Index> mate, parent;
    explicit Links(const std::vector<Token>& tokens) : mate(tokens.size(), none), parent(tokens.size(), none) {
        std::vector<Index> stack;
        for (Index i = 0; i < tokens.size(); ++i) {
            const auto s = tokens[i].text;
            parent[i] = stack.empty() ? none : stack.back();
            if (tokens[i].kind != Kind::punctuation) continue;
            if (opening(s)) stack.push_back(i);
            else if (closing(s) && !stack.empty() && pair_of(tokens[stack.back()].text, s)) {
                mate[i] = stack.back(); mate[stack.back()] = i; stack.pop_back();
            }
        }
    }
};

bool question_before(const std::vector<Token>& t, const Links& links, Index i) {
    unsigned pending = 0;
    for (unsigned n = 0; i && n < 128; ++n) {
        --i;
        if (comment(t[i])) continue;
        if (closing(t[i].text) && links.mate[i] != none) {
            i = links.mate[i];
            continue;
        }
        if (opening(t[i].text) || one_of(t[i].text, {";", ","}) || t[i].kind == Kind::directive) return false;
        if (t[i].text == ":") ++pending;
        if (t[i].text == "?") {
            if (!pending) return true;
            --pending;
        }
    }
    return false;
}

enum class Role { ordinary, declaration, named_argument, ternary, label };
struct Cpp2Roles {
    const std::vector<Token>& t;
    const Links& links;
    std::vector<Role> role;

    Index previous(Index i) const {
        for (unsigned n = 0; i && n < 64; ++n) {
            --i;
            if (!comment(t[i])) return i;
        }
        return none;
    }
    Index next(Index i) const {
        for (unsigned n = 0; ++i < t.size() && n < 64; ++n)
            if (!comment(t[i])) return i;
        return none;
    }
    bool at(Index i, std::string_view s) const { return i != none && t[i].text == s; }
    bool name(Index i) const { return i != none && t[i].kind == Kind::word; }
    bool boundary(Index i) const {
        const auto p = previous(i);
        return p == none || one_of(t[p].text, {";", "{", "}"}) || t[p].kind == Kind::directive;
    }
    bool parameter_boundary(Index i) const {
        const auto p = previous(i);
        return p != none && one_of(t[p].text, {"(", ","});
    }
    Cpp2Roles(const std::vector<Token>& tokens, const Links& l) : t(tokens), links(l), role(t.size(), Role::ordinary) {
        for (Index i = 0; i < t.size(); ++i) {
            if (t[i].text != ":" || t[i].kind != Kind::punctuation) continue;
            const auto p = previous(i), q = next(i);
            if (question_before(t, links, i)) { role[i] = Role::ternary; continue; }
            if (!name(p) || q == none) continue;
            if (boundary(p)) {
                if (one_of(t[q].text, {"case", "default", "if", "for", "while", "switch", "return", "break", "continue", "goto", "{"})) {
                    role[i] = Role::label;
                } else if (name(q) || at(q, "(") || at(q, "[")) {
                    Index j = q;
                    for (unsigned n = 0; j < t.size() && n < 96; ++j, ++n) {
                        if (comment(t[j])) continue;
                        if (t[j].text == "=") { role[i] = Role::declaration; break; }
                        if (one_of(t[j].text, {";", "{", "}", "?"}) || t[j].kind == Kind::directive) break;
                        if (opening(t[j].text)) {
                            if (links.mate[j] == none) break;
                            j = links.mate[j];
                        }
                    }
                    if (role[i] == Role::ordinary && name(q)) role[i] = Role::declaration;
                } else role[i] = Role::label;
            } else if (parameter_boundary(p)) {
                const auto group = links.parent[i];
                if (group != none && t[group].text == "(") {
                    const auto before = previous(group);
                    const auto end = links.mate[group];
                    const auto after = end == none ? none : next(end);
                    const bool parameters = (before != none && t[before].text == ":" && role[before] == Role::declaration) ||
                        (after != none && one_of(t[after].text, {"->", "=", "pre", "post", "requires", "{"}));
                    role[i] = parameters ? Role::declaration : Role::named_argument;
                }
            }
        }
    }
};

// Angle brackets are ambiguous in C++. Commit a group only after finding a
// balanced spelling and evidence from its name and the following token.
// Ordinary delimiter groups are skipped, so expressions inside parentheses
// (including shifts) cannot close an enclosing template argument list.
struct TemplateAngles {
    enum class Mark { ordinary, open, close };
    const std::vector<Token>& t;
    const Links& links;
    std::vector<Mark> mark;

    Index previous(Index i) const {
        while (i) {
            --i;
            if (!comment(t[i])) return i;
        }
        return none;
    }
    Index next(Index i) const {
        while (++i < t.size()) if (!comment(t[i])) return i;
        return none;
    }
    bool name(Index i) const { return i != none && t[i].kind == Kind::word; }
    bool at(Index i, std::string_view s) const { return i != none && t[i].text == s; }
    bool adjacent(Index a, Index b) const {
        return a != none && b != none && t[a].end == t[b].begin;
    }
    bool type_word(Index i) const {
        return name(i) && one_of(t[i].text, {"bool", "char", "char8_t", "char16_t", "char32_t", "wchar_t", "short", "int", "long", "signed", "unsigned", "float", "double", "void", "auto", "typename", "class", "struct", "const", "volatile", "decltype", "template"});
    }
    bool cast_name(Index i) const {
        return i != none && one_of(t[i].text, {"static_cast", "dynamic_cast", "const_cast", "reinterpret_cast"});
    }
    bool qualified(Index i) const {
        const auto p = previous(i);
        return at(p, "::") || at(p, "template");
    }
    bool candidate(Index i) const {
        const auto p = previous(i);
        if (!name(p)) return false;
        return at(p, "template") || cast_name(p) || qualified(p) || adjacent(p, i);
    }
    bool recognize(Index start) {
        if (!candidate(start)) return false;
        const auto head = previous(start);
        const bool declaration = at(head, "template");
        const bool strong = declaration || cast_name(head) || qualified(head);
        std::vector<Index> opens{start};
        std::vector<Index> closes;
        bool type_evidence = false;
        for (Index i = start + 1; i < t.size(); ++i) {
            const auto& tok = t[i];
            if (tok.disabled || tok.kind == Kind::directive || tok.kind == Kind::opaque || tok.kind == Kind::line_comment) return false;
            if (comment(tok)) continue;
            if (tok.kind != Kind::punctuation) {
                if (type_word(i) || at(i, "::")) type_evidence = true;
                continue;
            }
            const auto s = tok.text;
            if (s == "(" || s == "[") {
                if (links.mate[i] == none) return false;
                i = links.mate[i];
                continue;
            }
            if (s == "<") {
                if (!candidate(i)) return false;
                opens.push_back(i);
                type_evidence = true;
                continue;
            }
            if (s == ">" || s == ">>") {
                const Index count = s == ">>" ? 2 : 1;
                if (opens.size() < count) return false;
                closes.push_back(i);
                opens.resize(opens.size() - count);
                if (!opens.empty()) continue;
                const auto after = next(i);
                const bool continuation = after == none ||
                    (t[after].kind == Kind::punctuation && one_of(t[after].text, {"::", "(", "{", "[", ";", ",", ")", "]", "}", "*", "&", "&&", "=", ">", ">>"})) ||
                    name(after);
                if (!continuation) return false;
                // An unqualified expression such as a<b>c has no reliable
                // template evidence. Builtin types, nested templates and
                // qualified names provide stronger evidence.
                if (!strong && !type_evidence && !at(after, "(") && !at(after, "::")) return false;
                if (!strong && name(after) && !type_evidence) return false;
                mark[start] = Mark::open;
                // Revisit the accepted group to mark nested openings.
                for (Index j = start + 1; j < i; ++j) {
                    if (t[j].kind != Kind::punctuation) continue;
                    if (one_of(t[j].text, {"(", "["}) && links.mate[j] != none) {
                        j = links.mate[j];
                    } else if (t[j].text == "<") mark[j] = Mark::open;
                }
                for (const auto j : closes) mark[j] = Mark::close;
                return true;
            }
            // Operators and statement boundaries make the interpretation
            // uncertain. Defaults are supported in template parameter lists.
            if (one_of(s, {"::", ",", "*", "&", "&&", "..."}) || (declaration && s == "=")) {
                if (s == "::") type_evidence = true;
                continue;
            }
            return false;
        }
        return false;
    }
    TemplateAngles(const std::vector<Token>& tokens, const Links& l) : t(tokens), links(l), mark(t.size(), Mark::ordinary) {
        for (Index i = 0; i < t.size(); ++i) {
            if (t[i].kind == Kind::punctuation && t[i].text == "<" && mark[i] == Mark::ordinary && !t[i].disabled)
                recognize(i);
        }
    }
    bool space(Index i) const {
        const auto a = mark[i-1], b = mark[i];
        if (b == Mark::open) return t[i-1].text == "template";
        if (b == Mark::close || a == Mark::open) return false;
        if (a == Mark::close) {
            const auto s = t[i].text;
            if (one_of(s, {"::", "(", "[", "{", ";", ",", ")", "]", ">", ">>"})) return false;
            return true;
        }
        return false;
    }
    bool touches(Index i) const { return mark[i-1] != Mark::ordinary || mark[i] != Mark::ordinary; }
    bool adjacent_closes(Index i) const { return mark[i-1] == Mark::close && mark[i] == Mark::close; }
};

bool control(std::string_view s) {
    return one_of(s, {"if", "for", "while", "switch", "catch", "return", "co_return", "sizeof", "alignof", "decltype", "noexcept"});
}
bool binary(std::string_view s) {
    return one_of(s, {"=", "+", "-", "*", "/", "%", "==", "!=", "<", ">", "<=", ">=", "<=>", "&&", "||", "&", "|", "^", "<<", ">>", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "?", "->", "=>"});
}
bool unary_context(const std::vector<Token>& t, Index i) {
    if (!i) return true;
    const auto s = t[i-1].text;
    return opening(s) || one_of(s, {",", ";", ":", "return", "co_return"}) || binary(s);
}

// Only whitespace gaps are written. Separate punctuation must not merge into a
// different token, even when the preferred layout normally has no space.
bool needs_space(const std::vector<Token>& t, const Links& links, Index i, const Cpp2Roles* cpp2, const TemplateAngles* angles) {
    const auto& a = t[i-1];
    const auto& b = t[i];
    const auto x = a.text, y = b.text;
    if (comment(a) || comment(b)) return true;
    if (angles && angles->touches(i)) return angles->space(i);
    if (y == "," || y == ";" || y == ")" || y == "]" || y == "}" || y == "." || y == "::" || y == "->*" || y == ".*") return false;
    if (x == "(" || x == "[" || x == "." || x == "::" || x == "->*" || x == ".*") return false;
    if (y == ":") return cpp2 ? cpp2->role[i] == Role::ternary : question_before(t, links, i);
    if (x == ":") return true;
    if (y == "(") {
        if (control(x) || one_of(x, {"=", "->", ",", "return", "pre", "post", "inspect"})) return true;
        return false;
    }
    if (y == "[") return binary(x) || x == ",";
    if (y == "{") return x != "{";
    if (x == "{") return true;
    if (x == "," || x == ";") return true;
    if (y == "++" || y == "--") return binary(x) || one_of(x, {"return", "co_return", "throw"});
    if (x == "++" || x == "--") return !unary_context(t, i-1) && (word(b) || binary(y));
    if (y == "!" || y == "~") return true;
    if (x == "!" || x == "~") return false;
    if (one_of(x, {"+", "-", "*", "&"}) && unary_context(t, i-1)) return false;
    if (binary(x) || binary(y)) return true;
    return true;
}

unsigned count_newlines(std::string_view s) {
    return static_cast<unsigned>(std::count(s.begin(), s.end(), '\n'));
}
std::string_view gap_at(std::string_view source, const std::vector<Token>& t, Index i) {
    const auto begin = i ? t[i-1].end : 0;
    const auto end = i < t.size() ? t[i].begin : source.size();
    return source.substr(begin, end-begin);
}
std::string line_gap(std::string_view newline, const Style& style, unsigned depth, unsigned blanks = 0, unsigned extra = 0) {
    std::string out;
    for (unsigned n = 0; n <= blanks; ++n) append_format_bytes(out, newline);
    out += indentation(style, depth, extra);
    return out;
}
bool ends_line(std::string_view s) { return s.find('\n') != std::string_view::npos; }

// Brace classification is deliberately local. Initializer braces stay inline;
// function bodies, control blocks and Cpp2 = { bodies use block layout.
bool block_brace(const std::vector<Token>& t, Index i, Language language, const std::vector<bool>& block) {
    if (!i) return true;
    Index p = i-1;
    while (p && comment(t[p])) --p;
    const auto s = t[p].text;
    // A brace immediately inside another brace inherits its context.
    // In particular, the first element of = {{1,2},{3,4}} is a list.
    if (s == "{") return block[p];
    if (s == ")" || s == "else" || s == "try" || s == "do" || s == ";" || s == "}") return true;
    if (language == Language::cpp2 && (s == "=" || s == "->")) return true;
    for (unsigned n = 0; n < 24; ++n) {
        if (one_of(t[p].text, {"class", "struct", "enum", "namespace", "union", "switch", "inspect"})) return true;
        if (!p || one_of(t[p].text, {";", "{", "}", "="})) break;
        --p;
    }
    return false;
}
void layout_gaps(Layout& out, std::string_view source, Language language,
                 const Style& style, std::string_view newline, const Links& links,
                 const Cpp2Roles* cpp2, const TemplateAngles* angles) {
    const auto& t = out.document.tokens;
    std::vector<bool> block(t.size(), false);
    for (Index i = 0; i < t.size(); ++i) {
        if (t[i].text == "{" && t[i].kind == Kind::punctuation) block[i] = block_brace(t, i, language, block);
    }
    unsigned depth = 0, parens = 0;
    std::size_t column = 0;
    auto advance = [&](std::string_view s) {
        const auto last = s.rfind('\n');
        if (last == std::string_view::npos) column += s.size();
        else column = s.size()-last-1;
    };
    for (Index i = 0; i < t.size(); ++i) {
        const auto& cur = t[i];
        const auto old = gap_at(source, t, i);
        const auto prev = i ? t[i-1].text : std::string_view{};
        const auto now = cur.text;
        const bool close_block = now == "}" && links.mate[i] != none && block[links.mate[i]];
        if (close_block && depth) --depth;
        if ((now == ")" || now == "]") && parens) --parens;
        const bool protected_gap = cur.disabled || (i && t[i-1].disabled) || cur.kind == Kind::opaque ||
            (i && t[i-1].kind == Kind::opaque);
        std::string gap;
        if (protected_gap) gap = own_format_bytes(old);
        else if (!i) {
            if (old.starts_with("\xef\xbb\xbf")) gap = "\xef\xbb\xbf";
        } else if (cur.kind == Kind::directive || t[i-1].kind == Kind::directive || t[i-1].kind == Kind::line_comment) {
            gap = line_gap(newline, style, cur.kind == Kind::directive ? 0 : depth);
        } else if (style.break_blocks && style.brace_style != BraceStyle::preserve && now == "{" && block[i]) {
            gap = style.brace_style==BraceStyle::allman?line_gap(newline,style,depth):std::string(" ");
        } else if (style.break_blocks && style.brace_style != BraceStyle::preserve && prev == "}" &&
                   links.mate[i-1] != none && block[links.mate[i-1]] && one_of(now, {"else", "catch"})) {
            gap = style.brace_style==BraceStyle::allman?line_gap(newline,style,depth):std::string(" ");
        } else if (close_block && prev == "{") {
            gap = "";
        } else if (close_block && style.break_blocks) {
            gap = line_gap(newline, style, depth);
        } else if (prev == "{" && block[i-1] && style.break_blocks) {
            gap = line_gap(newline, style, depth);
        } else if (prev == ";" && !parens) {
            gap = line_gap(newline, style, depth);
        } else if (prev == "}" && links.mate[i-1] != none && block[links.mate[i-1]] &&
                   !one_of(now, {";", ",", ")", "]", "else", "catch", "while", "=", "->"}) && style.break_blocks) {
            gap = line_gap(newline, style, depth);
        } else if (cpp2 && cpp2->role[i-1] == Role::label && !parens && !ends_line(old)) {
            gap = line_gap(newline, style, depth);
        } else if (ends_line(old)) {
            const auto count = count_newlines(old);
            const unsigned blanks = std::min(count ? count-1 : 0, style.maximum_blank_lines);
            const unsigned continuation = parens && now != ")" && now != "]" ? style.continuation_indent : 0;
            gap = line_gap(newline, style, depth, blanks, continuation);
        } else if (cur.kind == Kind::line_comment || cur.kind == Kind::block_comment || comment(t[i-1])) {
            gap = " ";
        } else if (prev == "," && parens && style.column_limit && column + now.size() + 2 > style.column_limit) {
            gap = line_gap(newline, style, depth, 0, style.continuation_indent);
        } else {
            bool space = (angles && angles->touches(i) && now == "{" && block[i]) ||
                         needs_space(t, links, i, cpp2, angles);
            // Separate > tokens may close nested templates in C++.
            if (!space && old.size() && !prev.empty() && !now.empty() &&
                joined_operator(prev.back(), now.front()) && !(angles && angles->adjacent_closes(i))) space = true;
            if (space) gap = " ";
        }
        out.gaps[i] = std::move(gap);
        advance(borrow_format_bytes(out.gaps[i])); advance(now);
        if (cur.kind == Kind::punctuation) {
            if (now == "{" && block[i]) ++depth;
            if (now == "(" || now == "[") ++parens;
        }
    }
    const auto tail = gap_at(source, t, t.size());
    if (t.back().disabled || t.back().kind == Kind::opaque) out.gaps.back() = own_format_bytes(tail);
    else if (t.back().kind == Kind::directive && !tail.empty()) out.gaps.back() = own_format_bytes(tail);
    else if (style.final_newline) out.gaps.back() = own_format_bytes(newline);
}
} // namespace

Layout layout_cpp(std::string_view source, Language language, const Style& style, std::string_view newline) {
    Layout out;
    out.document = lex_cpp(source, style);
    const auto& t = out.document.tokens;
    out.gaps.resize(t.size()+1);
    if (t.empty()) {
        out.gaps[0] = own_format_bytes(source);
        return out;
    }
    const Links links(t);
    // Each language-specific analysis has one lexical owner. The synchronous
    // gap pass borrows it and completes before that owner is destroyed.
    if (language == Language::cpp2) {
        const Cpp2Roles cpp2(t, links);
        layout_gaps(out, source, language, style, newline, links, &cpp2, nullptr);
    } else if (language == Language::cpp) {
        const TemplateAngles angles(t, links);
        layout_gaps(out, source, language, style, newline, links, nullptr, &angles);
    } else {
        layout_gaps(out, source, language, style, newline, links, nullptr, nullptr);
    }
    return out;
}
} // namespace cx::fmt::detail
