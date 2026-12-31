// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"

#include <algorithm>
#include "cxfmt_ascii.hpp"
#include "cxfmt_owned_view.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace cx::fmt::detail {
namespace {
bool alpha(char c) { return formatter_ascii_alpha(static_cast<unsigned char>(c)) || c == '_'; }
bool digit(char c) { return formatter_ascii_digit(static_cast<unsigned char>(c)); }
bool alnum(char c) { return formatter_ascii_alnum(static_cast<unsigned char>(c)) || c == '_'; }
bool horizontal(char c) { return c == ' ' || c == '\t'; }
bool whitespace(char c) { return formatter_ascii_space(static_cast<unsigned char>(c)); }

std::string selected_newline(std::string_view source, const Style& style, std::string_view fallback) {
    if (style.newline == Newline::lf) return "\n";
    if (style.newline == Newline::crlf) return "\r\n";
    return own_format_bytes(fallback.empty() ? (source.find("\r\n") != std::string_view::npos ? "\r\n" : "\n") : fallback);
}

std::string gap_text(std::string_view source, std::size_t begin, std::size_t end) {
    return own_format_bytes(source.substr(begin, end - begin));
}

bool has_line_break(std::string_view text) {
    return text.find('\n') != std::string_view::npos || text.find('\r') != std::string_view::npos;
}

std::size_t line_count(std::string_view text) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') { ++n; if (i + 1 < text.size() && text[i + 1] == '\n') ++i; }
        else if (text[i] == '\n') ++n;
    }
    return n;
}

bool is_open(std::string_view s) { return s == "{" || s == "(" || s == "["; }
bool is_close(std::string_view s) { return s == "}" || s == ")" || s == "]"; }

bool tight_before(std::string_view s) {
    return s == ")" || s == "}" || s == "]" || s == ";" || s == "," || s == "." || s == "::";
}
bool tight_after(std::string_view s) {
    return s == "(" || s == "[" || s == "." || s == "::" || s == "@" || s == "$";
}

bool needs_space(std::string_view left, std::string_view right) {
    if (right == ";" || right == "," || right == ")" || right == "]" || right == "}" || right == "." || right == "::") return false;
    if (left == "(" || left == "[" || left == "." || left == "::" || left == "@" || left == "$" || left == "!" || left == "~") return false;
    if (right == "(" || right == "[") return false;
    if (left == "{" || right == "{") return true;
    if (left == ":" || left == "=" || left == "->" || left == "<" || left == ">" || left == "|" || left == "&") return true;
    if (right == ":" || right == "=" || right == "->" || right == "<" || right == ">" || right == "|" || right == "&") return true;
    if (left == ",") return true;
    if (left == ";") return true;
    return true;
}

bool is_wordish(Kind k) { return k == Kind::word || k == Kind::number || k == Kind::literal; }
}

Layout layout_capnp(std::string_view source, const Style& style, std::string_view newline) {
    Layout out;
    const std::string nl = selected_newline(source, style, newline);
    auto& tokens = out.document.tokens;
    std::vector<std::size_t> stack;
    std::size_t i = 0;
    while (i < source.size()) {
        if (whitespace(source[i])) { ++i; continue; }
        const std::size_t start = i;
        const char c = source[i];
        if (c == '#') {
            while (i < source.size() && source[i] != '\n' && source[i] != '\r') ++i;
            tokens.push_back({Kind::line_comment, start, i, source.substr(start, i - start), false});
            continue;
        }
        if (c == '\'' || c == '"') {
            const char quote = c;
            ++i;
            bool closed = false;
            while (i < source.size()) {
                if (source[i] == '\\') { i += std::min<std::size_t>(2, source.size() - i); continue; }
                if (source[i] == quote) { ++i; closed = true; break; }
                if (source[i] == '\n' || source[i] == '\r') break;
                ++i;
            }
            if (!closed) out.document.diagnostics.push_back(diagnostic(source, "capnp.unterminated-string", "unterminated Cap'n Proto string literal", start, i));
            tokens.push_back({Kind::literal, start, i, source.substr(start, i - start), false});
            continue;
        }
        if (alpha(c)) {
            ++i; while (i < source.size() && alnum(source[i])) ++i;
            tokens.push_back({Kind::word, start, i, source.substr(start, i - start), false});
            continue;
        }
        if (digit(c)) {
            ++i; while (i < source.size() &&
                (alnum(source[i]) || source[i] == '.' ||
                 ((source[i]=='+'||source[i]=='-')&&i>start&&(source[i-1]=='e'||source[i-1]=='E')))) ++i;
            tokens.push_back({Kind::number, start, i, source.substr(start, i - start), false});
            continue;
        }
        if (c == '-' && i + 1 < source.size() && source[i + 1] == '>') i += 2;
        else if (c == ':' && i + 1 < source.size() && source[i + 1] == ':') i += 2;
        else ++i;
        const std::string_view punct = source.substr(start, i - start);
        tokens.push_back({Kind::punctuation, start, i, punct, false});
        if (is_open(punct)) stack.push_back(start);
        else if (is_close(punct)) {
            const std::string_view expected = punct == "}" ? "{" : punct == "]" ? "[" : "(";
            if (stack.empty() || source[stack.back()] != expected[0])
                out.document.diagnostics.push_back(diagnostic(source, "capnp.unbalanced-delimiter", "unmatched closing delimiter", start, i));
            else stack.pop_back();
        }
    }
    for (std::size_t pos : stack)
        out.document.diagnostics.push_back(diagnostic(source, "capnp.unclosed-delimiter", "unclosed delimiter", pos, pos + 1));

    out.gaps.resize(tokens.size() + 1);
    if (tokens.empty()) { out.gaps[0] = gap_text(source, 0, source.size()); return out; }
    std::vector<unsigned> depth_before(tokens.size(), 0);
    unsigned depth = 0;
    for (std::size_t k = 0; k < tokens.size(); ++k) {
        if (tokens[k].text == "}") depth = depth ? depth - 1 : 0;
        if (tokens[k].text == ")" || tokens[k].text == "]") depth = depth ? depth - 1 : 0;
        depth_before[k] = depth;
        if (tokens[k].text == "{" || tokens[k].text == "(" || tokens[k].text == "[") ++depth;
    }

    out.gaps[0] = gap_text(source, 0, tokens.front().begin);
    for (std::size_t k = 1; k < tokens.size(); ++k) {
        const Token& a = tokens[k - 1];
        const Token& b = tokens[k];
        const std::string_view l = a.text, r = b.text;
        const std::string_view old = source.substr(a.end, b.begin - a.end);
        const bool line_comment = a.kind == Kind::line_comment;
        const bool old_lines = has_line_break(old);
        const unsigned d = depth_before[k];
        std::string g;
        if (line_comment) {
            g = nl + indentation(style, d);
        } else if (b.kind == Kind::line_comment) {
            g = " ";
        } else if (l == ";") {
            g = nl + indentation(style, d);
            if (k < tokens.size() && tokens[k].kind == Kind::line_comment) g = " ";
        } else if (l == "{") {
            if (r == "}") g.clear();
            else g = nl + indentation(style, d);
        } else if (r == "}") {
            g = nl + indentation(style, d);
        } else if (r == "{") {
            g = " ";
        } else if (old_lines) {
            const std::size_t lines = line_count(old);
            const std::size_t blanks = lines > 1 ? std::min<std::size_t>(style.maximum_blank_lines, lines - 1) : 0;
            g.assign(nl);
            for (std::size_t q = 0; q < blanks; ++q) g += nl;
            g += indentation(style, d);
        } else if (r == "@" || r == "$" || r == ":") {
            g = " ";
        } else if (l == ":" || ((l == "-" || l == "+") && b.kind == Kind::number)) {
            g.clear();
        } else if (r == "(" && a.kind == Kind::number && k > 1 && tokens[k-2].text == "@") {
            g = " ";
        } else if (tight_before(r) || tight_after(l)) {
            g.clear();
        } else if (l == ",") {
            g = " ";
        } else if (is_wordish(a.kind) && is_wordish(b.kind)) {
            g = " ";
        } else if (needs_space(l, r)) {
            g = " ";
        }
        out.gaps[k] = std::move(g);
    }
    const Token& last = tokens.back();
    if (last.kind == Kind::line_comment) out.gaps.back() = has_line_break(source.substr(last.end)) ? nl : (style.final_newline ? nl : "");
    else if (style.final_newline) out.gaps.back() = nl;
    else out.gaps.back() = gap_text(source, last.end, source.size()).empty() ? "" : (has_line_break(source.substr(last.end)) ? nl : "");
    return out;
}
} // namespace cx::fmt::detail
