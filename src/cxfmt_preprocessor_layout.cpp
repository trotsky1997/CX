// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_preprocessor_layout.hpp"
#include "cxfmt_internal.hpp"
#include "cxfmt_owned_view.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace cx::fmt {
namespace {

bool horizontal(char c) { return c == ' ' || c == '\t'; }
bool identifier(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

struct Line {
    std::size_t begin, end, next;
};

std::vector<Line> lines_of(std::string_view s) {
    std::vector<Line> lines;
    for (std::size_t p = 0; p < s.size();) {
        const auto end = s.find_first_of("\r\n", p);
        if (end == std::string_view::npos) {
            lines.push_back({p, s.size(), s.size()});
            break;
        }
        auto next = end + 1;
        if (s[end] == '\r' && next < s.size() && s[next] == '\n') ++next;
        lines.push_back({p, end, next});
        p = next;
    }
    return lines;
}

bool spliced(std::string_view s, Line l) {
    return l.next > l.end && l.end > l.begin && s[l.end - 1] == '\\';
}

std::string make_indent(std::size_t columns, const Style& style) {
    const std::size_t width = style.indent_width ? style.indent_width : 1u;
    if (!style.use_tabs) return std::string(columns, ' ');
    return std::string(columns / width, '\t') + std::string(columns % width, ' ');
}

// Restrict continuation changes to simple replacement lists. In particular,
// comments, quotes, #, ## and unusual backslashes keep the entire body intact.
// Existing leading whitespace is required so that changing its width cannot
// introduce a preprocessing-token separator where none existed before.
bool simple_define(std::string_view s, const std::vector<Line>& lines,
                   std::size_t first, std::size_t last, std::size_t after_name) {
    for (std::size_t n = first; n <= last; ++n) {
        const auto l = lines[n];
        std::size_t p = n == first ? after_name : l.begin;
        if (n != first && (p == l.end || !horizontal(s[p]))) return false;
        const auto end = n < last ? l.end - 1 : l.end;
        for (; p < end; ++p) {
            const char c = s[p];
            if (identifier(c) || horizontal(c)) continue;
            if (c == '/' && p + 1 < end && (s[p + 1] == '/' || s[p + 1] == '*')) return false;
            if (std::string_view("()+-*/%&|^~!<>=?:,.;[]{}").find(c) == std::string_view::npos)
                return false;
        }
    }
    return true;
}

} // namespace

std::vector<Edit> plan_preprocessor_layout(std::string_view source, Language language,
                                          const Style& style, std::optional<ByteRange> range) {
    std::vector<Edit> edits;
    if (language != Language::c && language != Language::cpp) return edits;
    if (range && (range->begin > range->end || range->end > source.size())) return edits;
    const auto lines = lines_of(source);
    const auto document = detail::lex_cpp(source, style);
    std::size_t depth = 0;
    const auto replace_indent = [&](std::size_t begin, std::size_t end, std::size_t columns) {
        if (columns > 4096 || (range && (begin < range->begin || end > range->end))) return;
        const auto token = std::lower_bound(document.tokens.begin(), document.tokens.end(), end,
            [](const detail::Token& value, std::size_t point) { return value.end <= point; });
        if (token != document.tokens.end() && token->disabled && token->begin <= end) return;
        auto replacement = make_indent(columns, style);
        if (source.substr(begin, end - begin) != detail::borrow_format_bytes(replacement))
            edits.push_back({{begin, end}, std::move(replacement)});
    };
    for (std::size_t i = 0; i < lines.size();) {
        const std::size_t first = i;
        std::size_t last = i;
        // A physical line following a splice is never a new directive.
        while (last + 1 < lines.size() && spliced(source, lines[last])) ++last;
        i = last + 1;
        const auto line = lines[first];
        const auto indent_begin = line.begin == 0 && source.starts_with("\xef\xbb\xbf") ? 3 : line.begin;
        std::size_t p = indent_begin;
        while (p < line.end && horizontal(source[p])) ++p;
        const auto directive = std::lower_bound(document.tokens.begin(), document.tokens.end(), p,
            [](const detail::Token& token, std::size_t point) { return token.begin < point; });
        if (directive == document.tokens.end() || directive->begin != p ||
            directive->kind != detail::Kind::directive) continue;
        const auto introducer = p;
        p += source[p] == '#' ? 1 : 2;
        while (p < line.end && horizontal(source[p])) ++p;
        const auto name_begin = p;
        while (p < line.end && identifier(source[p])) ++p;
        const auto name = source.substr(name_begin, p - name_begin);
        const bool opening = name == "if" || name == "ifdef" || name == "ifndef";
        const bool closing = name == "endif";
        const bool branch = name == "else" || name == "elif" || name == "elifdef" || name == "elifndef";
        const bool known = opening || closing || branch || name == "define" || name == "undef" ||
            name == "include" || name == "embed" || name == "pragma" || name == "error" ||
            name == "warning" || name == "line";
        if (!known) continue;
        const std::size_t level = (closing || branch) && depth ? depth - 1 : depth;
        const std::size_t width = style.indent_width ? style.indent_width : 1u;
        // Check before multiplying, including for very large caller styles.
        if (level <= 4096 / width) {
            const auto columns = level * width;
            replace_indent(indent_begin, introducer, columns);
            if (name == "define" && level > 0 && last > first &&
                style.continuation_indent <= 4096 - columns &&
                simple_define(source, lines, first, last, p)) {
                for (std::size_t n = first + 1; n <= last; ++n) {
                    auto q = lines[n].begin;
                    while (q < lines[n].end && horizontal(source[q])) ++q;
                    replace_indent(lines[n].begin, q, columns + style.continuation_indent);
                }
            }
        }
        if (closing && depth) --depth;
        if (opening) ++depth;
    }
    return edits;
}

} // namespace cx::fmt
