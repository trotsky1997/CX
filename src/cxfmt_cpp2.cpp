// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_cpp2.hpp"
#include "cxfmt_cpp2_parameter_modes.hpp"
#include "cxfmt_cpp2_import_layout.hpp"
#include "cxfmt_cpp2_contract_layout.hpp"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;

bool is_comment(const Token& t) {
    return t.kind == Kind::line_comment || t.kind == Kind::block_comment;
}

bool is_punct(const Token& t, std::string_view text) {
    return t.kind == Kind::punctuation && t.text == text;
}

bool is_name(const Token& t) {
    return t.kind == Kind::word;
}

bool has_newline(std::string_view text) {
    return text.find('\n') != std::string_view::npos;
}

bool is_protected(const Token& t) {
    return t.disabled || is_comment(t) || t.kind == Kind::directive ||
           t.kind == Kind::opaque || has_newline(t.text);
}

bool configured_macro(const Token& t, const Style& style) {
    if (!is_name(t)) return false;
    if (std::find(style.macros.begin(), style.macros.end(), t.text) != style.macros.end())
        return true;
    if (!style.preserve_uppercase_macros) return false;
    bool uppercase = false;
    for (char c : t.text) {
        if (c >= 'a' && c <= 'z') return false;
        if (c >= 'A' && c <= 'Z') uppercase = true;
        else if (!(c >= '0' && c <= '9') && c != '_') return false;
    }
    return uppercase;
}

bool protects_line(const std::vector<Token>& t, Index i, Index end, const Style& style) {
    if (is_protected(t[i])) return true;
    if (!is_name(t[i])) return false;
    if (std::find(style.macros.begin(), style.macros.end(), t[i].text) != style.macros.end())
        return true;
    // An uppercase type such as T is not a macro invocation. Preserve
    // uppercase identifiers used as calls, including their argument spacing.
    return i + 1 < end && is_punct(t[i + 1], "(") && configured_macro(t[i], style);
}

// Recognize a qualified type name. More complex type syntax is left untouched.
bool type_name(const std::vector<Token>& t, Index& i, Index end) {
    if (i == end || !is_name(t[i])) return false;
    ++i;
    while (i < end && is_punct(t[i], "::")) {
        if (i + 1 >= end || !is_name(t[i + 1])) return false;
        i += 2;
    }
    return true;
}

struct Declaration {
    bool valid = false;
    bool body = false;
    std::vector<std::optional<std::string_view>> gaps;
};

// Gap entries describe whitespace immediately before each token in the line.
// Expression text is never rewritten by this recognizer.
Declaration declaration(const std::vector<Token>& t, Index first, Index end) {
    Declaration d;
    if (end - first < 3 || !is_name(t[first]) || !is_punct(t[first + 1], ":"))
        return d;
    d.gaps.resize(end - first);
    auto gap = [&](Index i, std::string_view s) { d.gaps[i - first] = s; };
    gap(first + 1, "");
    gap(first + 2, " ");
    Index i = first + 2;
    auto consume_type = [&]() {
        const Index start = i;
        if (!type_name(t, i, end)) return false;
        for (Index j = start + 1; j < i; ++j) gap(j, "");
        return true;
    };
    const bool function = is_punct(t[i], "(");
    if (function) {
        ++i;
        if (i == end) return {};
        if (!is_punct(t[i], ")")) {
            for (;;) {
                if (i + 1 < end && is_name(t[i + 1]) &&
                    (t[i].text == "in" || t[i].text == "out" || t[i].text == "inout" ||
                     t[i].text == "move" || t[i].text == "copy" || t[i].text == "forward")) {
                    gap(i, i == first + 3 ? "" : " ");
                    ++i;
                }
                if (i + 2 >= end || !is_name(t[i]) || !is_punct(t[i + 1], ":"))
                    return {};
                gap(i, i == first + 3 ? "" : " ");
                gap(i + 1, "");
                gap(i + 2, " ");
                i += 2;
                if (!consume_type() || i == end) return {};
                if (is_punct(t[i], ")")) break;
                if (!is_punct(t[i], ",")) return {};
                gap(i, "");
                if (++i == end) return {};
            }
        }
        gap(i++, "");
        if (i < end && is_punct(t[i], "->")) {
            gap(i++, " ");
            if (i == end) return {};
            gap(i, " ");
            if (!consume_type()) return {};
        }
    } else if (!consume_type()) {
        return {};
    }
    while (function && i < end && is_name(t[i]) && (t[i].text == "pre" || t[i].text == "post")) {
        gap(i++, " ");
        if (i < end && is_punct(t[i], "<")) {
            gap(i++, "");
            if (i == end || !is_name(t[i])) return {};
            gap(i, "");
            if (!consume_type()) return {};
            while (i < end && is_punct(t[i], ",")) {
                gap(i++, "");
                if (i == end || !is_name(t[i])) return {};
                gap(i, " ");
                if (!consume_type()) return {};
            }
            if (i == end || !is_punct(t[i], ">")) return {};
            gap(i++, "");
        }
        if (i == end || !is_punct(t[i], "(")) return {};
        gap(i++, "");
        if (i == end || is_punct(t[i], ")")) return {};
        gap(i, "");
        unsigned nested = 1;
        while (i < end && nested) {
            if (is_punct(t[i], "(")) ++nested;
            else if (is_punct(t[i], ")")) --nested;
            if (!nested) gap(i, "");
            ++i;
        }
        if (nested) return {};
    }
    if (i == end) return {};
    if (is_punct(t[i], ";")) {
        if (i + 1 != end) return {};
        gap(i, "");
    } else if (is_punct(t[i], "=")) {
        gap(i++, " ");
        if (i == end) return {};
        gap(i, " ");
        if (is_punct(t[i], "{") && i + 1 == end) {
            d.body = true;
        } else {
            // Only flat arithmetic over simple operands is supported here.
            // Calls, compound types and nested expressions remain source-owned.
            const auto atom = [](const Token& value) {
                return is_name(value) || value.kind == Kind::number || value.kind == Kind::literal;
            };
            if (!atom(t[i++])) return {};
            while (i < end && !is_punct(t[i], ";")) {
                if (function || !(is_punct(t[i], "+") || is_punct(t[i], "-") ||
                    is_punct(t[i], "*") || is_punct(t[i], "/") || is_punct(t[i], "%"))) return {};
                gap(i++, " ");
                if (i == end || !atom(t[i])) return {};
                gap(i++, " ");
            }
            if (i + 1 != end || !is_punct(t[i], ";")) return {};
            gap(i, "");
        }
    } else {
        return {};
    }
    d.valid = true;
    return d;
}

// Recognize a complete inline function before handing it to the general
// layout engine. Restrict the handoff to a single physical line so unrelated
// declarations and protected regions retain their Cpp2 layout rules.
bool inline_function(const std::vector<Token>& t, Index first, Index end) {
    if (end-first < 7 || !is_name(t[first]) || !is_punct(t[first+1], ":") ||
        !is_punct(t[first+2], "(")) return false;
    Index open = first + 3;
    while (open < end && !is_punct(t[open], "{")) ++open;
    if (open == end) return false;
    const auto prefix = declaration(t, first, open + 1);
    if (!prefix.valid || !prefix.body) return false;
    unsigned depth = 1;
    Index close = open + 1;
    for (; close < end && depth; ++close) {
        if (is_punct(t[close], "{")) ++depth;
        else if (is_punct(t[close], "}")) --depth;
    }
    if (depth) return false;
    return close == end || (close + 1 == end && is_punct(t[close], ";"));
}

// Parameter-mode edits use offsets relative to the supplied line. Layout
// gaps use token indices in the full document. Only replace an exact gap.
void apply_mode_gaps(Layout& out, Index first, Index end,
                     const Cpp2ParameterModesResult& plan) {
    if (!plan.supported) return;
    const auto& t = out.document.tokens;
    const Index base = t[first].begin;
    Index i = first + 1;
    for (const auto& edit : plan.edits) {
        const Index begin = base + edit.range.begin;
        const Index finish = base + edit.range.end;
        while (i < end && t[i].begin < finish) ++i;
        if (i < end && t[i - 1].end == begin && t[i].begin == finish)
            out.gaps[i] = edit.replacement;
    }
}
} // namespace

Layout layout_cpp2(std::string_view source, const Style& style,
                   std::string_view newline) {
    Layout out;
    out.document = lex_cpp(source, style);
    const auto& t = out.document.tokens;
    out.gaps.resize(t.size() + 1);
    for (Index i = 0; i <= t.size(); ++i) {
        const Index begin = i ? t[i - 1].end : 0;
        const Index end = i < t.size() ? t[i].begin : source.size();
        out.gaps[i] = source.substr(begin, end - begin);
    }
    if (t.empty()) return out;

    // Process complete physical lines. A token spanning lines, a comment,
    // directive, disabled region or macro protects the entire affected line.
    unsigned depth = 0;
    for (Index first = 0; first < t.size();) {
        Index end = first + 1;
        while (end < t.size() && !has_newline(source.substr(t[end - 1].end,
                                                           t[end].begin - t[end - 1].end)))
            ++end;
        bool protected_line = false;
        for (Index i = first; i < end; ++i)
            protected_line = protected_line || protects_line(t, i, end, style);

        if (!protected_line && depth == 0 && inline_function(t, first, end)) {
            auto line = source.substr(t[first].begin, t[end-1].end - t[first].begin);
            auto body = layout_cpp(line, Language::cpp2, style, newline);
            for (Index j = first+1; j < end; ++j) out.gaps[j] = std::move(body.gaps[j-first]);
            if (end == t.size() && out.gaps.back().empty()) out.gaps.back() = std::move(body.gaps.back());
            first = end;
            continue;
        }
        // Split a physical line only if *all* its semicolon-terminated
        // declarations are recognized, so a later opaque construct is untouched.
        if (!protected_line && is_punct(t[end-1], ";")) {
            std::vector<std::pair<Index, Declaration>> declarations;
            for (Index j = first; j < end;) {
                auto next = j;
                while (next < end && !is_punct(t[next], ";")) ++next;
                auto item = declaration(t, j, ++next);
                if (!item.valid || item.body) { declarations.clear(); break; }
                declarations.emplace_back(j, std::move(item));
                j = next;
            }
            if (declarations.size() > 1) {
                for (const auto& [start, item] : declarations) {
                    if (start != first) out.gaps[start] = std::string(newline) + indentation(style, depth);
                    for (Index j = 1; j < item.gaps.size(); ++j)
                        if (item.gaps[j]) out.gaps[start+j] = *item.gaps[j];
                }
                if (end == t.size() && out.gaps.back().empty() && style.final_newline) out.gaps.back() = newline;
                first = end;
                continue;
            }
        }
        Declaration d;
        Cpp2ParameterModesResult mode_plan;
        if (!protected_line) {
            d = declaration(t, first, end);
            if (!d.valid && end > first + 2) {
                const auto line = source.substr(t[first].begin, t[end - 1].end - t[first].begin);
                mode_plan = plan_cpp2_parameter_modes(line, style);
                apply_mode_gaps(out, first, end, mode_plan);
            }
        }
        const bool closing = !protected_line && is_punct(t[first], "}") &&
            (end == first + 1 || (end == first + 2 && is_punct(t[first + 1], ";")));
        const unsigned line_depth = closing && depth ? depth - 1 : depth;
        if (d.valid || mode_plan.supported || closing) {
            // Keep the original line endings and blank lines in the leading gap.
            auto& leading = out.gaps[first];
            const auto last = leading.rfind('\n');
            if (last != std::string::npos) {
                leading.erase(last + 1);
                leading += indentation(style, line_depth);
            } else if (first == 0 && leading.find("\xef\xbb\xbf") == std::string::npos) {
                leading = indentation(style, line_depth);
            }
            if (d.valid) {
                for (Index i = first + 1; i < end; ++i)
                    if (d.gaps[i - first]) out.gaps[i] = *d.gaps[i - first];
            } else if (closing && end == first + 2) {
                out.gaps[first + 1].clear();
            }
        }
        // Track lexical braces on unsupported lines as well. Literal and
        // comment contents are individual tokens and do not contribute.
        for (Index i = first; i < end; ++i) {
            if (t[i].disabled || t[i].kind != Kind::punctuation) continue;
            if (is_punct(t[i], "{")) ++depth;
            else if (is_punct(t[i], "}") && depth) --depth;
        }
        first = end;
    }
    // Only add a final newline when the last line is a supported declaration.
    if (style.final_newline && !has_newline(out.gaps.back()) &&
        !is_protected(t.back()) && is_punct(t.back(), ";")) {
        Index first = t.size() - 1;
        while (first && !has_newline(source.substr(t[first - 1].end,
                                                     t[first].begin - t[first - 1].end)))
            --first;
        bool safe = true;
        for (Index i = first; i < t.size(); ++i)
            safe = safe && !protects_line(t, i, t.size(), style);
        if (safe && (declaration(t, first, t.size()).valid ||
            plan_cpp2_parameter_modes(source.substr(t[first].begin, t.back().end - t[first].begin), style).supported))
            out.gaps.back() = newline;
    }
    format_cpp2_import_gaps(out, style, newline);
    layout_cpp2_contracts(out, style);
    return out;
}
} // namespace cx::fmt::detail
