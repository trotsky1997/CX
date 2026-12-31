// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_module_imports.hpp"
#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::fmt::detail {
namespace {
using Index = std::size_t;

enum class Declaration { none, global_fragment, module, private_fragment, import };

bool is_comment(const Token& token) {
    return token.kind == Kind::line_comment || token.kind == Kind::block_comment;
}
bool is_word(const Token& token, std::string_view value) {
    return token.kind == Kind::word && token.text == value;
}
bool punctuation(const Token& token, std::string_view value) {
    return token.kind == Kind::punctuation && token.text == value;
}
bool has_line_break(std::string_view gap) {
    return gap.find_first_of("\r\n") != std::string_view::npos;
}
std::size_t line_breaks(std::string_view gap) {
    std::size_t count = 0;
    for (Index i = 0; i < gap.size(); ++i) {
        if (gap[i] == '\r') {
            ++count;
            if (i + 1 < gap.size() && gap[i + 1] == '\n') ++i;
        } else if (gap[i] == '\n') {
            ++count;
        }
    }
    return count;
}
std::string indent_of(std::string_view gap) {
    const auto p = gap.find_last_of("\r\n");
    if (p == std::string_view::npos) return {};
    const auto tail = gap.substr(p + 1);
    if (tail.find_first_not_of(" \t") != std::string_view::npos) return {};
    return own_format_bytes(tail);
}
bool editable(const std::vector<Token>& tokens, Index i) {
    return i < tokens.size() && !tokens[i].disabled && tokens[i].kind != Kind::opaque;
}
bool editable_gap(const std::vector<Token>& tokens, Index i) {
    return editable(tokens, i) && (!i || editable(tokens, i - 1));
}
void set_gap(Layout& layout, Index i, std::string value) {
    if (i < layout.gaps.size() && editable_gap(layout.document.tokens, i))
        layout.gaps[i] = std::move(value);
}

// Parse the declaration grammar before changing any gaps. In particular, a
// contextual keyword followed by an expression must not consume a later ';'.
Declaration declaration(const std::vector<Token>& t, Index first, Index& end) {
    Index i = first;
    bool exported = false;
    if (i < t.size() && is_word(t[i], "export")) {
        exported = true;
        ++i;
    }
    if (i >= t.size()) return Declaration::none;
    const bool module = is_word(t[i], "module");
    const bool importing = is_word(t[i], "import");
    if (!module && !importing) return Declaration::none;
    ++i;
    if (module && !exported && i < t.size() && punctuation(t[i], ";")) {
        end = i;
        return Declaration::global_fragment;
    }
    if (module && !exported && i + 1 < t.size() && punctuation(t[i], ":") &&
        is_word(t[i + 1], "private") && i + 2 < t.size() && punctuation(t[i + 2], ";")) {
        end = i + 2;
        return Declaration::private_fragment;
    }
    if (i >= t.size()) return Declaration::none;
    if (importing && t[i].kind == Kind::literal) {
        ++i;
    } else if (importing && punctuation(t[i], "<")) {
        // Header names may be lexed as several tokens. Keep their spelling and
        // original internal adjacency, including punctuation in paths.
        ++i;
        const Index contents = i;
        while (i < t.size() && !punctuation(t[i], ">")) {
            if (!editable(t, i) || is_comment(t[i]) || t[i].kind == Kind::directive ||
                punctuation(t[i], ";") || punctuation(t[i], "<")) return Declaration::none;
            ++i;
        }
        if (i == contents || i >= t.size()) return Declaration::none;
        ++i;
    } else {
        if (importing && punctuation(t[i], ":")) ++i;
        if (i >= t.size() || t[i].kind != Kind::word) return Declaration::none;
        ++i;
        while (i < t.size() && punctuation(t[i], ".")) {
            if (i + 1 >= t.size() || t[i + 1].kind != Kind::word) return Declaration::none;
            i += 2;
        }
        if (i < t.size() && punctuation(t[i], ":")) {
            if (i + 1 >= t.size() || t[i + 1].kind != Kind::word) return Declaration::none;
            i += 2;
            while (i < t.size() && punctuation(t[i], ".")) {
                if (i + 1 >= t.size() || t[i + 1].kind != Kind::word) return Declaration::none;
                i += 2;
            }
        }
    }
    if (i >= t.size() || !punctuation(t[i], ";")) return Declaration::none;
    end = i;
    return module ? Declaration::module : Declaration::import;
}

void format_declaration(Layout& layout, std::string_view source, Index first, Index end) {
    const auto& t = layout.document.tokens;
    Index keyword = first;
    if (is_word(t[keyword], "export")) ++keyword;
    const Index operand = keyword + 1;
    if (operand >= end) return;

    // Restore source adjacency within header names. The ordinary C++ layout
    // treats '<', '>' and path punctuation as operators.
    if (is_word(t[keyword], "import") && punctuation(t[operand], "<")) {
        for (Index i = operand + 1; i < end; ++i) {
            set_gap(layout, i, own_format_bytes(source.substr(t[i - 1].end, t[i].begin - t[i - 1].end)));
        }
        set_gap(layout, operand, " ");
        set_gap(layout, end, "");
        return;
    }

    set_gap(layout, operand, " ");
    for (Index i = operand; i < end; ++i) {
        if (punctuation(t[i], ".") || punctuation(t[i], ":")) {
            if (i != operand) set_gap(layout, i, "");
            if (i + 1 < end) set_gap(layout, i + 1, "");
        }
    }
    set_gap(layout, end, "");
}
} // namespace

void format_module_import_gaps(Layout& layout, std::string_view source, const Style& style, std::string_view newline) {
    const auto& tokens = layout.document.tokens;
    if (tokens.empty() || layout.gaps.size() != tokens.size() + 1) return;

    Declaration previous = Declaration::none;
    Index previous_end = tokens.size();
    for (Index i = 0; i < tokens.size();) {
        if (!editable(tokens, i) || is_comment(tokens[i]) || tokens[i].kind == Kind::directive) {
            previous = Declaration::none;
            ++i;
            continue;
        }
        const bool boundary = i == 0 || has_line_break(borrow_format_bytes(layout.gaps[i])) ||
            punctuation(tokens[i - 1], ";") || tokens[i - 1].kind == Kind::directive;
        Index end = i;
        const auto kind = boundary ? declaration(tokens, i, end) : Declaration::none;
        bool safe = kind != Declaration::none;
        if (safe) {
            for (Index j = i; j <= end; ++j) {
                if (!editable_gap(tokens, j)) {
                    safe = false;
                    break;
                }
            }
        }
        if (!safe) {
            previous = Declaration::none;
            ++i;
            continue;
        }

        format_declaration(layout, source, i, end);
        const bool adjacent = previous_end < tokens.size() && previous_end + 1 == i;
        const auto breaks = line_breaks(borrow_format_bytes(layout.gaps[i]));
        const auto indent = indent_of(borrow_format_bytes(layout.gaps[i]));
        if (adjacent && previous == Declaration::module && kind == Declaration::import) {
            set_gap(layout, i, own_format_bytes(newline) + own_format_bytes(newline) + indent);
        } else if (adjacent && previous == Declaration::import && kind == Declaration::import && breaks > 1) {
            const auto blanks = std::min(breaks - 1, static_cast<std::size_t>(style.maximum_blank_lines));
            std::string gap;
            for (std::size_t n = 0; n <= blanks; ++n) append_format_bytes(gap, newline);
            gap += indent;
            set_gap(layout, i, std::move(gap));
        }
        previous = kind;
        previous_end = end;
        i = end + 1;
    }
}
} // namespace cx::fmt::detail
