#include "cxlint.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {
namespace {

struct SignificantToken {
    const Token* token;
};

bool is_identifier(const Token& token, std::string_view spelling) {
    return token.kind == TokenKind::identifier && token.text == spelling;
}

bool is_punct(const Token& token, std::string_view spelling) {
    return token.kind == TokenKind::punctuation && token.text == spelling;
}

bool is_fundamental(std::string_view spelling) {
    return spelling == "void" || spelling == "bool" || spelling == "char" ||
           spelling == "signed" || spelling == "unsigned" || spelling == "short" ||
           spelling == "int" || spelling == "long" || spelling == "float" ||
           spelling == "double" || spelling == "wchar_t" || spelling == "char8_t" ||
           spelling == "char16_t" || spelling == "char32_t";
}

bool is_type_word(const Token& token) {
    return token.kind == TokenKind::identifier && is_fundamental(token.text);
}

bool statement_boundary(const std::vector<SignificantToken>& tokens, std::size_t at) {
    if (at == 0) return true;
    const Token& previous = *tokens[at - 1].token;
    return is_punct(previous, ";") || is_punct(previous, "{") || is_punct(previous, "}");
}

// Accept only a plain, non-pointer, non-reference fundamental type specifier.
// The deliberately small grammar avoids interpreting arbitrary declarators as aliases.
bool typedef_declaration(const std::vector<SignificantToken>& tokens, std::size_t at,
                         std::size_t& name_index) {
    if (!is_identifier(*tokens[at].token, "typedef")) return false;
    std::size_t i = at + 1;
    if (i >= tokens.size() || !is_type_word(*tokens[i].token)) return false;
    while (i < tokens.size() && is_type_word(*tokens[i].token)) ++i;
    if (i >= tokens.size() || tokens[i].token->kind != TokenKind::identifier) return false;
    name_index = i;
    return i + 1 < tokens.size() && is_punct(*tokens[i + 1].token, ";");
}

struct LocalDeclaration {
    std::size_t scope;
    std::size_t offset;
    std::string_view name;
    bool is_const;
    bool is_bool;
};

bool plain_local_declaration(const std::vector<SignificantToken>& tokens, std::size_t at,
                             std::size_t scope, LocalDeclaration& declaration,
                             std::size_t& end_index) {
    if (!statement_boundary(tokens, at)) return false;
    std::size_t i = at;
    bool is_const = false;
    if (is_identifier(*tokens[i].token, "const")) {
        is_const = true;
        ++i;
    }
    if (i >= tokens.size() || !is_type_word(*tokens[i].token)) return false;
    bool is_bool = is_identifier(*tokens[i].token, "bool");
    while (i < tokens.size() && is_type_word(*tokens[i].token)) ++i;
    if (i < tokens.size() && is_identifier(*tokens[i].token, "const")) { is_const = true; ++i; }
    if (i >= tokens.size() || tokens[i].token->kind != TokenKind::identifier) return false;

    const std::size_t name_index = i;
    ++i;
    // A named fundamental local has a known type even with a call initializer.
    // Nested expression parentheses and brackets are supported; a top-level
    // comma or brace still leaves this deliberately small grammar.
    if (i < tokens.size() && is_punct(*tokens[i].token, "=")) {
        ++i;
        if (i >= tokens.size() || is_punct(*tokens[i].token, ";")) return false;
        std::vector<std::string_view> delimiters;
        while (i < tokens.size()) {
            const auto& token = *tokens[i].token;
            if (token.kind == TokenKind::directive ||
                is_punct(token, "{") || is_punct(token, "}")) return false;
            if (is_punct(token, "(")) delimiters.push_back(")");
            else if (is_punct(token, "[")) delimiters.push_back("]");
            else if (is_punct(token, ")") || is_punct(token, "]")) {
                if (delimiters.empty() || delimiters.back() != token.text) return false;
                delimiters.pop_back();
            } else if (is_punct(token, ";")) {
                if (!delimiters.empty()) return false;
                break;
            } else if (is_punct(token, ",") && delimiters.empty()) return false;
            ++i;
        }
        if (!delimiters.empty()) return false;
    }
    if (i >= tokens.size() || !is_punct(*tokens[i].token, ";")) return false;
    declaration = {scope, tokens[name_index].token->offset, tokens[name_index].token->text, is_const, is_bool};
    end_index = i;
    return true;
}

} // namespace

void local_rules(std::span<const Token> tokens, std::vector<Finding>& output) {
    std::vector<SignificantToken> significant;
    significant.reserve(tokens.size());
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const Token& token = tokens[i];
        // Comments are trivia. Directives are barriers and cannot participate in
        // a declaration or expression match.
        if (token.kind == TokenKind::comment) continue;
        if (token.kind == TokenKind::directive) {
            significant.push_back({&token});
            continue;
        }
        significant.push_back({&token});
    }

    std::vector<std::size_t> scope_stack{0};
    std::size_t next_scope = 1;
    std::vector<LocalDeclaration> declarations;
    std::vector<std::size_t> scope_at(significant.size());

    for (std::size_t i = 0; i < significant.size(); ++i) {
        const Token& token = *significant[i].token;
        scope_at[i] = scope_stack.back();
        if (token.kind == TokenKind::directive) continue;
        if (is_punct(token, "{")) {
            scope_stack.push_back(next_scope++);
            continue;
        }
        if (is_punct(token, "}")) {
            if (scope_stack.size() > 1) scope_stack.pop_back();
            continue;
        }
        if (is_identifier(token, "typedef")) {
            std::size_t name_index = 0;
            if (typedef_declaration(significant, i, name_index)) {
                const Token& name = *significant[name_index].token;
                output.push_back({"cx.modern.typedef-alias",
                                  "Consider replacing this simple typedef with a using alias.",
                                  Severity::note, token.offset,
                                  significant[name_index + 1].token->offset +
                                      significant[name_index + 1].token->text.size() - token.offset,
                                  std::nullopt});
            }
        }
        LocalDeclaration declaration{};
        std::size_t end_index = i;
        if (scope_stack.back() && plain_local_declaration(significant, i, scope_stack.back(), declaration, end_index))
            declarations.push_back(declaration);
    }

    auto local_at = [&](std::size_t token_index, std::string_view name) -> const LocalDeclaration* {
        const auto scope = scope_at[token_index];
        const auto offset = significant[token_index].token->offset;
        const LocalDeclaration* found = nullptr;
        for (const auto& candidate : declarations) {
            if (candidate.scope != scope || candidate.offset >= offset || candidate.name != name) continue;
            if (found) return nullptr;
            found = &candidate;
        }
        return found;
    };

    // Match the lexer spelling of the namespace separator as a single token.
    for (std::size_t i = 0; i + 5 < significant.size(); ++i) {
        const Token& std_token = *significant[i].token;
        if (!is_identifier(std_token, "std") ||
            !is_punct(*significant[i + 1].token, "::") ||
            !is_identifier(*significant[i + 2].token, "move") ||
            !is_punct(*significant[i + 3].token, "(") ||
            significant[i + 4].token->kind != TokenKind::identifier ||
            !is_punct(*significant[i + 5].token, ")")) continue;
        const Token& name = *significant[i + 4].token;
        const auto* declaration = local_at(i, name.text);
        if (declaration && declaration->is_const) {
            const Token& close = *significant[i + 5].token;
            output.push_back({"cx.modern.redundant-move-const",
                              "This move expression refers to a simple const local; the const qualification is retained.",
                              Severity::note, std_token.offset,
                              close.offset + close.text.size() - std_token.offset, std::nullopt});
        }
    }

    for (std::size_t i = 0; i + 2 < significant.size(); ++i) {
        const Token& name = *significant[i].token;
        if (name.kind != TokenKind::identifier ||
            !(is_punct(*significant[i + 1].token, "==") ||
              is_punct(*significant[i + 1].token, "!="))) continue;
        const Token& literal = *significant[i + 2].token;
        if (!is_identifier(literal, "true") && !is_identifier(literal, "false")) continue;
        if (i && (is_punct(*significant[i - 1].token, ".") ||
                  is_punct(*significant[i - 1].token, "->") ||
                  is_punct(*significant[i - 1].token, "::"))) continue;
        const auto* declaration = local_at(i, name.text);
        if (declaration && declaration->is_bool) {
            output.push_back({"cx.modern.literal-bool-comparison",
                              "This simple bool local is compared with a boolean literal; consider using the value or its negation.",
                              Severity::note, name.offset,
                              literal.offset + literal.text.size() - name.offset, std::nullopt});
        }
    }

}

} // namespace cx::lint
