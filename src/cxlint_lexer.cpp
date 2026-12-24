#include "cxlint.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace cx::lint {
namespace {

constexpr bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

constexpr bool is_ascii_alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

constexpr bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }

constexpr bool is_ident_start(unsigned char c) noexcept {
    return c == '_' || c == '$' || is_ascii_alpha(static_cast<char>(c)) || c >= 0x80;
}

constexpr bool is_ident_continue(unsigned char c) noexcept {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

constexpr bool is_hex(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_oct(char c) noexcept { return c >= '0' && c <= '7'; }

bool starts_with(std::string_view s, std::size_t at, std::string_view value) noexcept {
    return at <= s.size() && value.size() <= s.size() - at && s.substr(at, value.size()) == value;
}

bool is_newline_at(std::string_view s, std::size_t i) noexcept {
    return i < s.size() && (s[i] == '\n' || s[i] == '\r');
}

std::size_t newline_end(std::string_view s, std::size_t i) noexcept {
    if (s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n') return i + 2;
    return i + 1;
}

bool escaped_newline_at(std::string_view s, std::size_t i) noexcept {
    return i + 1 < s.size() && s[i] == '\\' && is_newline_at(s, i + 1);
}

struct LiteralStart {
    std::size_t prefix_size;
    char quote;
    bool raw;
};

std::optional<LiteralStart> literal_start(std::string_view s, std::size_t i) noexcept {
    if (i >= s.size()) return std::nullopt;
    if (s[i] == '\'' || s[i] == '"') return LiteralStart{0, s[i], false};

    constexpr std::string_view raw_prefixes[]{
        "u8R\"", "uR\"", "UR\"", "LR\"", "R\"", "u8\"", "u\"", "U\"", "L\""};

    for (auto p : raw_prefixes) {
        if (starts_with(s, i, p)) return LiteralStart{p.size() - 1, '"', p.find('R') != std::string_view::npos};
    }
    if (starts_with(s, i, "L'")) return LiteralStart{1, '\'', false};
    if (starts_with(s, i, "u8'")) return LiteralStart{2, '\'', false};
    if (starts_with(s, i, "u'")) return LiteralStart{1, '\'', false};
    if (starts_with(s, i, "U'")) return LiteralStart{1, '\'', false};
    return std::nullopt;
}

bool valid_raw_delimiter_char(char c) noexcept {
    return c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v' &&
           c != '(' && c != ')' && c != '\\';
}

std::optional<std::size_t> scan_literal(std::string_view s, std::size_t start,
                                        const LiteralStart& lit) noexcept {
    const std::size_t quote_at = start + lit.prefix_size;
    if (lit.raw) {
        std::size_t open = quote_at + 1;
        std::size_t paren = open;
        while (paren < s.size() && s[paren] != '(') {
            if (paren - open >= 16 || !valid_raw_delimiter_char(s[paren])) return std::nullopt;
            ++paren;
        }
        if (paren == s.size()) return std::nullopt;
        const auto delimiter = s.substr(open, paren - open);
        std::size_t p = paren + 1;
        while (p < s.size()) {
            if (s[p] == ')' && p + delimiter.size() + 1 < s.size() &&
                s.substr(p + 1, delimiter.size()) == delimiter && s[p + 1 + delimiter.size()] == '"')
                return p + delimiter.size() + 2;
            ++p;
        }
        return std::nullopt;
    }

    std::size_t p = quote_at + 1;
    while (p < s.size()) {
        if (s[p] == lit.quote) return p + 1;
        if (s[p] == '\\') {
            if (p + 1 >= s.size()) return std::nullopt;
            if (is_newline_at(s, p + 1)) {
                p = newline_end(s, p + 1);
                continue;
            }
            ++p;
            if (s[p] == 'x') {
                ++p;
                while (p < s.size() && is_hex(s[p])) ++p;
                continue;
            }
            if (s[p] == 'u' || s[p] == 'U') {
                const std::size_t required = s[p] == 'u' ? 4 : 8;
                ++p;
                for (std::size_t n = 0; n < required; ++n) {
                    if (p >= s.size() || !is_hex(s[p])) return std::nullopt;
                    ++p;
                }
                continue;
            }
            if (is_oct(s[p])) {
                for (std::size_t n = 0; n < 2 && p + 1 < s.size() && is_oct(s[p + 1]); ++n) ++p;
            }
            ++p;
            continue;
        }
        if (is_newline_at(s, p)) return std::nullopt;
        ++p;
    }
    return std::nullopt;
}

bool pp_number_start(std::string_view s, std::size_t i) noexcept {
    if (i >= s.size()) return false;
    if (is_digit(s[i])) return true;
    return s[i] == '.' && i + 1 < s.size() && is_digit(s[i + 1]);
}

bool pp_number_continue(std::string_view s, std::size_t i) noexcept {
    if (i >= s.size()) return false;
    const char c = s[i];
    return is_ident_continue(static_cast<unsigned char>(c)) || c == '.' || c == '\'';
}

bool is_pp_exponent_sign(std::string_view s, std::size_t i) noexcept {
    if (i == 0 || i >= s.size() || (s[i] != '+' && s[i] != '-')) return false;
    const char prev = s[i - 1];
    return prev == 'e' || prev == 'E' || prev == 'p' || prev == 'P';
}

constexpr std::string_view operators[]{
    "%:%:", "<=>", ">>=", "<<=", "->*", "...", "##", "::", "->", ".*", "++", "--",
    "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "*=", "/=", "%=", "+=", "-=",
    "&=", "^=", "|=", "<%", "%>", "<:", ":>", "%:", "[", "]", "(", ")", "{", "}",
    ".", "&", "*", "+", "-", "~", "!", "/", "%", "<", ">", "^", "|", "?"};

constexpr std::array<std::string_view, 6> tail_operators{"=", ":", ";", ",", "#", "\\"};

std::size_t punctuation_size(std::string_view s, std::size_t i) noexcept {
    for (auto op : operators) if (starts_with(s, i, op)) return op.size();
    for (auto op : tail_operators) if (starts_with(s, i, op)) return op.size();
    return 1;
}

struct DirectiveScan {
    std::size_t end;
    bool closed;
};

DirectiveScan scan_directive(std::string_view s, std::size_t i) noexcept {
    std::size_t p = i;
    while (p < s.size()) {
        if (escaped_newline_at(s, p)) {
            p = newline_end(s, p + 1);
            continue;
        }
        if (is_newline_at(s, p)) return {p, true};
        ++p;
    }
    return {p, true};
}

} // namespace

Lexed lex(std::string_view source) {
    Lexed result;
    std::size_t i = 0;
    bool beginning_of_line = true;

    auto add = [&](TokenKind kind, std::size_t begin, std::size_t end) {
        result.tokens.push_back(Token{kind, begin, source.substr(begin, end - begin)});
    };

    while (i < source.size()) {
        if (is_space(source[i])) {
            if (is_newline_at(source, i)) {
                i = newline_end(source, i);
                beginning_of_line = true;
            } else {
                ++i;
            }
            continue;
        }

        if (beginning_of_line && source[i] == '#') {
            const auto directive = scan_directive(source, i);
            add(TokenKind::directive, i, directive.end);
            i = directive.end;
            beginning_of_line = false;
            continue;
        }

        if (starts_with(source, i, "//")) {
            const std::size_t begin = i;
            i += 2;
            while (i < source.size()) {
                if (escaped_newline_at(source, i)) {
                    i = newline_end(source, i + 1);
                    continue;
                }
                if (is_newline_at(source, i)) break;
                ++i;
            }
            add(TokenKind::comment, begin, i);
            beginning_of_line = false;
            continue;
        }

        if (starts_with(source, i, "/*")) {
            const std::size_t begin = i;
            std::size_t p = i + 2;
            while (p + 1 < source.size() && !starts_with(source, p, "*/")) ++p;
            if (p + 1 >= source.size()) {
                result.error = Finding{"lex.unterminated-comment", "unterminated block comment", Severity::error,
                                       begin, source.size() - begin, std::nullopt};
                return result;
            }
            i = p + 2;
            add(TokenKind::comment, begin, i);
            for (std::size_t q = begin; q < i; ++q) {
                if (is_newline_at(source, q)) {
                    beginning_of_line = true;
                    if (source[q] == '\r' && q + 1 < i && source[q + 1] == '\n') ++q;
                }
            }
            continue;
        }

        if (const auto lit = literal_start(source, i)) {
            const std::size_t begin = i;
            const auto end = scan_literal(source, i, *lit);
            if (!end) {
                result.error = Finding{"lex.malformed-literal", "unterminated or malformed literal", Severity::error,
                                       begin, source.size() - begin, std::nullopt};
                return result;
            }
            i = *end;
            add(TokenKind::literal, begin, i);
            beginning_of_line = false;
            continue;
        }

        if (pp_number_start(source, i)) {
            const std::size_t begin = i++;
            while (i < source.size()) {
                if (pp_number_continue(source, i)) {
                    ++i;
                    continue;
                }
                if (is_pp_exponent_sign(source, i)) {
                    ++i;
                    continue;
                }
                if (escaped_newline_at(source, i)) {
                    i = newline_end(source, i + 1);
                    continue;
                }
                break;
            }
            add(TokenKind::number, begin, i);
            beginning_of_line = false;
            continue;
        }

        const auto byte = static_cast<unsigned char>(source[i]);
        if (is_ident_start(byte)) {
            const std::size_t begin = i++;
            while (i < source.size() && is_ident_continue(static_cast<unsigned char>(source[i]))) ++i;
            add(TokenKind::identifier, begin, i);
            beginning_of_line = false;
            continue;
        }

        if (escaped_newline_at(source, i)) {
            // Keep a splice opaque; token boundaries across it cannot be safely inferred here.
            const std::size_t begin = i;
            i = newline_end(source, i + 1);
            add(TokenKind::punctuation, begin, i);
            beginning_of_line = false;
            continue;
        }

        const std::size_t begin = i;
        i += punctuation_size(source, i);
        add(TokenKind::punctuation, begin, i);
        beginning_of_line = false;
    }
    return result;
}

} // namespace cx::lint
