// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp2_parameter_modes.hpp"
#include "cxfmt_owned_view.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;

bool punct(const Token& token, std::string_view text) {
    return token.kind == Kind::punctuation && token.text == text;
}

bool name(const Token& token) { return token.kind == Kind::word; }

bool protected_token(const Token& token) {
    return token.disabled || token.kind == Kind::line_comment ||
           token.kind == Kind::block_comment || token.kind == Kind::directive ||
           token.kind == Kind::opaque || token.text.find('\n') != std::string_view::npos;
}

bool mode(const Token& token) {
    constexpr std::array<std::string_view, 6> modes{
        "in", "inout", "out", "move", "copy", "forward"};
    return name(token) && std::find(modes.begin(), modes.end(), token.text) != modes.end();
}

struct Change { Index begin; Index end; std::string replacement; };

bool add_gap(std::string_view source, const Token& left, const Token& right,
             std::string_view wanted, std::vector<Change>& changes) {
    const auto begin = left.end;
    const auto end = right.begin;
    if (begin > end || end > source.size()) return false;
    for (Index i = begin; i < end; ++i) {
        const char c = source[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
    }
    if (source.substr(begin, end - begin) != wanted) {
        // Adjacent token gaps are generated strictly in source order.
        if (!changes.empty() && (begin <= changes.back().begin || begin < changes.back().end))
            return false;
        changes.push_back({begin, end, own_format_bytes(wanted)});
    }
    return true;
}

} // namespace

Cpp2ParameterModesResult plan_cpp2_parameter_modes(std::string_view source,
                                                    const Style& style) {
    Cpp2ParameterModesResult result;
    const Document document = lex_cpp(source, style);
    const auto& tokens = document.tokens;
    if (!document.diagnostics.empty() || tokens.size() < 6) return result;
    // This planner owns only one physical line (an optional trailing
    // newline is outside the token span). Do not collapse multi-line gaps.
    if (source.substr(tokens.front().begin, tokens.back().end - tokens.front().begin)
            .find_first_of("\r\n") != std::string_view::npos) return result;

    // Accept a declaration prefix `name: (` or `name : (`. The lexer owns all
    // tokenization, so nested expressions and literal contents stay opaque.
    Index open = tokens.size();
    for (Index i = 0; i + 2 < tokens.size(); ++i) {
        if (name(tokens[i]) && punct(tokens[i + 1], ":") && punct(tokens[i + 2], "(")) {
            open = i + 2;
            break;
        }
    }
    if (open == tokens.size()) return result;

    Index close = open + 1;
    unsigned depth = 1;
    for (; close < tokens.size(); ++close) {
        if (protected_token(tokens[close])) return result;
        if (punct(tokens[close], "(")) ++depth;
        else if (punct(tokens[close], ")") && --depth == 0) break;
    }
    if (close == tokens.size()) return result;

    for (Index i = 0; i < tokens.size(); ++i)
        if (protected_token(tokens[i])) return result;

    std::vector<Change> changes;
    if (open != 2 || !add_gap(source, tokens[open - 2], tokens[open - 1], "", changes) ||
        !add_gap(source, tokens[open - 1], tokens[open], " ", changes)) return result;
    bool saw_mode = false;
    if (!add_gap(source, tokens[open], tokens[open + 1], "", changes)) return result;

    Index segment = open + 1;
    unsigned parens = 0, brackets = 0, braces = 0, angles = 0;
    for (Index i = open + 1; i <= close; ++i) {
        const bool at_end = i == close;
        const bool comma = !at_end && punct(tokens[i], ",") &&
            parens == 0 && brackets == 0 && braces == 0 && angles == 0;
        if (!at_end && !comma) {
            if (punct(tokens[i], "(")) ++parens;
            else if (punct(tokens[i], ")") && parens) --parens;
            else if (punct(tokens[i], "[")) ++brackets;
            else if (punct(tokens[i], "]") && brackets) --brackets;
            else if (punct(tokens[i], "{")) ++braces;
            else if (punct(tokens[i], "}") && braces) --braces;
            else if (punct(tokens[i], "<")) ++angles;
            else if (punct(tokens[i], ">") && angles) --angles;
            continue;
        }

        if (segment == i) return Cpp2ParameterModesResult{};
        // A parameter is `mode name : type [= default-expression]`. Requiring
        // this shape avoids altering ordinary C++ parameter lists.
        const bool explicit_mode = mode(tokens[segment]);
        const Index parameter = segment + (explicit_mode ? 1 : 0);
        if (parameter + 2 >= i || !name(tokens[parameter]) || !punct(tokens[parameter + 1], ":"))
            return {};
        saw_mode = saw_mode || explicit_mode;
        if ((explicit_mode && !add_gap(source, tokens[segment], tokens[parameter], " ", changes)) ||
            !add_gap(source, tokens[parameter], tokens[parameter + 1], "", changes) ||
            !add_gap(source, tokens[parameter + 1], tokens[parameter + 2], " ", changes))
            return {};
        Index equal = i;
        unsigned p = 0, b = 0, c = 0, a = 0;
        for (Index j = parameter + 2; j < i; ++j) {
            if (punct(tokens[j], "(")) ++p;
            else if (punct(tokens[j], ")") && p) --p;
            else if (punct(tokens[j], "[")) ++b;
            else if (punct(tokens[j], "]") && b) --b;
            else if (punct(tokens[j], "{")) ++c;
            else if (punct(tokens[j], "}") && c) --c;
            else if (punct(tokens[j], "<")) ++a;
            else if (punct(tokens[j], ">") && a) --a;
            else if (punct(tokens[j], "=") && !p && !b && !c && !a) { equal = j; break; }
        }
        if (equal == parameter + 2) return Cpp2ParameterModesResult{};
        if (equal < i) {
            if (!add_gap(source, tokens[equal - 1], tokens[equal], " ", changes) ||
                equal + 1 == i || !add_gap(source, tokens[equal], tokens[equal + 1], " ", changes))
                return Cpp2ParameterModesResult{};
        }
        if (comma) {
            if (!add_gap(source, tokens[i - 1], tokens[i], "", changes) ||
                !add_gap(source, tokens[i], tokens[i + 1], " ", changes)) return result;
        }
        segment = i + 1;
    }

    if (!saw_mode || !add_gap(source, tokens[close - 1], tokens[close], "", changes)) return {};
    if (close + 1 < tokens.size() && punct(tokens[close + 1], "->") &&
        !add_gap(source, tokens[close], tokens[close + 1], " ", changes)) return {};
    result.supported = true;
    for (const auto& change : changes) {
        if (!result.edits.empty() && change.begin < result.edits.back().range.end) return {};
        result.edits.push_back(Edit{change.begin, change.end, change.replacement});
    }
    result.changed = !result.edits.empty();
    return result;
}

} // namespace cx::fmt::detail
