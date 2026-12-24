#include "cxlint.hpp"

#include <string_view>

namespace cx::lint {
namespace {

// Comments do not interrupt a token sequence. Other opaque tokens, including
// directives and literals, remain visible and therefore act as barriers.
std::size_t next_code_token(std::span<const Token> tokens, std::size_t index) {
    while (index < tokens.size() && tokens[index].kind == TokenKind::comment) {
        ++index;
    }
    return index;
}

bool is_text(const Token& token, std::string_view text) {
    return token.text == text;
}

bool is_decimal_integer(const Token& token) {
    if (token.kind != TokenKind::number || token.text.empty()) {
        return false;
    }
    for (const char ch : token.text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    return true;
}

bool is_zero_integer(const Token& token) {
    return is_decimal_integer(token) &&
           token.text.find_first_not_of('0') == std::string_view::npos;
}

bool is_supported_type(const Token& token) {
    if (token.kind != TokenKind::identifier) {
        return false;
    }
    return token.text == "int" || token.text == "long" || token.text == "short" ||
           token.text == "signed" || token.text == "unsigned" || token.text == "float" ||
           token.text == "double" || token.text == "char";
}

bool is_float_type(const Token& token) {
    return token.kind == TokenKind::identifier &&
           (token.text == "float" || token.text == "double");
}

// Requiring a statement boundary avoids matching examples in parentheses,
// templates, function arguments, and other expression contexts.
bool starts_declaration(std::span<const Token> tokens, std::size_t type_index) {
    std::size_t previous = type_index;
    while (previous > 0) {
        --previous;
        if (tokens[previous].kind == TokenKind::comment) {
            continue;
        }
        const Token& token = tokens[previous];
        return token.kind == TokenKind::directive || is_text(token, ";") ||
               is_text(token, "{") || is_text(token, "}");
    }
    return true;
}

} // namespace

void arithmetic_rules(std::span<const Token> tokens, std::vector<Finding>& output) {
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const bool is_return = tokens[i].kind == TokenKind::identifier &&
                               is_text(tokens[i], "return");
        std::size_t numerator;
        if (is_return) {
            numerator = next_code_token(tokens, i + 1);
        } else {
            if (!is_supported_type(tokens[i]) || !starts_declaration(tokens, i)) {
                continue;
            }
            const std::size_t name = next_code_token(tokens, i + 1);
            if (name >= tokens.size() || tokens[name].kind != TokenKind::identifier) {
                continue;
            }
            const std::size_t assign = next_code_token(tokens, name + 1);
            if (assign >= tokens.size() || !is_text(tokens[assign], "=")) {
                continue;
            }
            numerator = next_code_token(tokens, assign + 1);
        }
        if (numerator >= tokens.size() || !is_decimal_integer(tokens[numerator])) {
            continue;
        }
        const std::size_t op = next_code_token(tokens, numerator + 1);
        if (op >= tokens.size() || (!is_text(tokens[op], "/") && !is_text(tokens[op], "%"))) {
            continue;
        }
        const std::size_t denominator = next_code_token(tokens, op + 1);
        if (denominator >= tokens.size() || !is_decimal_integer(tokens[denominator])) {
            continue;
        }
        const std::size_t semicolon = next_code_token(tokens, denominator + 1);
        if (semicolon >= tokens.size() || !is_text(tokens[semicolon], ";")) {
            continue;
        }

        if (is_text(tokens[op], "%")) {
            if (is_zero_integer(tokens[denominator])) {
                output.push_back(Finding{
                    "cx.numeric.literal-remainder-by-zero",
                    "Integer literal remainder has a zero denominator.",
                    Severity::warning,
                    tokens[op].offset,
                    tokens[denominator].offset + tokens[denominator].text.size() -
                        tokens[op].offset,
                    std::nullopt});
            }
            continue;
        }

        if (is_zero_integer(tokens[denominator])) {
            output.push_back(Finding{
                "cx.numeric.literal-divide-by-zero",
                "Integer literal division has a zero denominator.",
                Severity::warning,
                tokens[op].offset,
                tokens[denominator].offset + tokens[denominator].text.size() -
                    tokens[op].offset,
                std::nullopt});
            continue;
        }

        if (is_return || !is_float_type(tokens[i]) || is_zero_integer(tokens[numerator]) ||
            tokens[numerator].text == tokens[denominator].text) {
            continue;
        }

        // The operands are plain decimal integers and the quotient is known to
        // truncate before conversion to the declared floating-point type.
        const auto parse_value = [](std::string_view text, unsigned long long& value) {
            value = 0;
            for (const char ch : text) {
                const unsigned digit = static_cast<unsigned>(ch - '0');
                if (value > (static_cast<unsigned long long>(-1) - digit) / 10) {
                    return false;
                }
                value = value * 10 + digit;
            }
            return true;
        };
        unsigned long long numerator_value = 0;
        unsigned long long denominator_value = 0;
        if (!parse_value(tokens[numerator].text, numerator_value) ||
            !parse_value(tokens[denominator].text, denominator_value) ||
            numerator_value % denominator_value == 0) {
            continue;
        }

        output.push_back(Finding{
            "cx.numeric.integer-division",
            "Integer division truncates the value before conversion to the floating-point variable.",
            Severity::warning,
            tokens[numerator].offset,
            tokens[denominator].offset + tokens[denominator].text.size() -
                tokens[numerator].offset,
            std::nullopt});
    }
}

} // namespace cx::lint
