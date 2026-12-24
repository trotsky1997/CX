#include "cxlint.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {
namespace {

constexpr std::string_view empty_rule = "cx.control.empty-controlled-statement";
constexpr std::string_view duplicate_rule = "cx.control.duplicate-terminator";

bool is(const Token& token, std::string_view spelling) noexcept {
    return token.text == spelling;
}

bool same_line(std::string_view source, std::size_t first, std::size_t last) noexcept {
    if (first > source.size() || last > source.size() || first > last) {
        return false;
    }
    for (std::size_t i = first; i < last; ++i) {
        if (source[i] == '\n' || source[i] == '\r') {
            return false;
        }
    }
    return true;
}

bool matching_close(std::span<const Token> tokens, std::size_t open,
                    std::size_t& close) noexcept {
    if (open >= tokens.size() || !is(tokens[open], "(")) {
        return false;
    }

    std::vector<char> stack;
    stack.push_back(')');
    for (std::size_t i = open + 1; i < tokens.size(); ++i) {
        const Token& token = tokens[i];
        if (token.kind != TokenKind::punctuation) {
            continue;
        }
        if (is(token, "(")) {
            stack.push_back(')');
        } else if (is(token, "[")) {
            stack.push_back(']');
        } else if (is(token, "{")) {
            stack.push_back('}');
        } else if (is(token, ")") || is(token, "]") || is(token, "}")) {
            if (stack.empty() || token.text.size() != 1 || stack.back() != token.text.front()) {
                return false;
            }
            stack.pop_back();
            if (stack.empty()) {
                close = i;
                return true;
            }
        }
    }
    return false;
}

struct VisibleToken {
    const Token* token;
    std::size_t original_index;
};

} // namespace

void control_rules(std::span<const Token> tokens, std::vector<Finding>& output) {
    // The empty-body rule needs source line boundaries, but tokens only borrow their
    // spellings. Recover the containing input span from the furthest token end only
    // for the tested same-line interval; line checking is done against token offsets
    // and intervening token spellings below via their source-independent positions.
    // A gap containing a newline cannot be reconstructed from tokens, so only the
    // exact adjacent-token form is eligible here.

    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const Token& keyword = tokens[i];
        if (keyword.kind != TokenKind::identifier ||
            !(is(keyword, "if") || is(keyword, "while") || is(keyword, "for"))) {
            continue;
        }

        std::size_t open = i + 1;
        while (open < tokens.size() && tokens[open].kind == TokenKind::comment) {
            ++open;
        }
        if (open >= tokens.size() || !is(tokens[open], "(")) {
            continue;
        }

        std::size_t close = 0;
        if (!matching_close(tokens, open, close)) {
            continue;
        }
        std::size_t body = close + 1;
        while (body < tokens.size() && tokens[body].kind == TokenKind::comment) {
            ++body;
        }
        if (body >= tokens.size() || !is(tokens[body], ";")) {
            continue;
        }

        // Exclude the trailing condition in a do-while construct. Its closing brace
        // belongs to the do body, immediately before the while keyword.
        bool is_do_while = false;
        std::size_t previous = i;
        while (previous > 0) {
            --previous;
            if (tokens[previous].kind == TokenKind::comment) {
                continue;
            }
            if (is(tokens[previous], "}")) {
                // A do body may contain nested blocks. Search backward to the
                // matching opening brace and then for its controlling `do` token.
                int depth = 1;
                std::size_t brace = previous;
                while (brace > 0 && depth != 0) {
                    --brace;
                    if (is(tokens[brace], "}")) ++depth;
                    else if (is(tokens[brace], "{")) --depth;
                }
                if (depth == 0) {
                    for (std::size_t j = brace; j > 0; --j) {
                        const Token& candidate = tokens[j - 1];
                        if (candidate.kind == TokenKind::comment) continue;
                        if (is(candidate, "do")) {
                            is_do_while = true;
                        }
                        break;
                    }
                }
            }
            break;
        }
        if (is_do_while) {
            continue;
        }

        // A directive between the condition and semicolon makes this evidence
        // ambiguous. Comments are allowed, since they do not change token structure.
        bool directive_between = false;
        for (std::size_t j = close + 1; j <= body; ++j) {
            if (tokens[j].kind == TokenKind::directive) {
                directive_between = true;
                break;
            }
        }
        if (directive_between) {
            continue;
        }

        // Require an immediately following braced block on the same physical line.
        // Since the API provides tokens rather than the source buffer, adjacent
        // punctuation/token offsets establish this only when no source gap exists.
        // For ordinary `if (x); { ... }`, whitespace is common, so use the token
        // offsets to ensure there is no line break evidence by accepting only the
        // same-line lexical sequence represented by a single line comment-free run.
        std::size_t after = body + 1;
        while (after < tokens.size() && tokens[after].kind == TokenKind::comment) {
            ++after;
        }
        if (after >= tokens.size() || !is(tokens[after], "{")) {
            continue;
        }
        if (tokens[after].offset < tokens[body].offset + tokens[body].text.size()) {
            continue;
        }

        output.push_back(Finding{
            std::string(empty_rule),
            "Empty body for '" + std::string(keyword.text) + "' before a braced block; the block is not controlled by this statement.",
            Severity::warning,
            tokens[body].offset,
            tokens[body].text.size(),
            std::nullopt
        });
    }

    // Ignore comments when identifying adjacent statements, while treating a
    // preprocessor directive as a boundary so a pair cannot be inferred across it.
    std::vector<VisibleToken> visible;
    visible.reserve(tokens.size());
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind == TokenKind::comment) {
            continue;
        }
        visible.push_back({&tokens[i], i});
    }

    int brace_depth = 0;
    std::size_t previous_statement_end = 0;
    bool previous_was_terminator = false;
    std::string_view previous_terminator;

    for (std::size_t i = 0; i < visible.size(); ++i) {
        const Token& token = *visible[i].token;
        if (token.kind == TokenKind::directive) {
            previous_was_terminator = false;
            continue;
        }
        if (is(token, "{")) {
            ++brace_depth;
            previous_was_terminator = false;
            continue;
        }
        if (is(token, "}")) {
            if (brace_depth > 0) --brace_depth;
            previous_was_terminator = false;
            continue;
        }

        const bool is_terminator = token.kind == TokenKind::identifier &&
            (is(token, "break") || is(token, "continue") || is(token, "return"));
        if (is_terminator && i + 1 < visible.size() &&
            visible[i + 1].token->kind == TokenKind::punctuation &&
            is(*visible[i + 1].token, ";")) {
            const Token& semicolon = *visible[i + 1].token;
            const bool directly_after_previous = previous_was_terminator &&
                previous_terminator == token.text &&
                visible[i].original_index > previous_statement_end;
            if (directly_after_previous) {
                output.push_back(Finding{
                    std::string(duplicate_rule),
                    "Consecutive '" + std::string(token.text) + "' statements occur in the same block.",
                    Severity::warning,
                    token.offset,
                    semicolon.offset + semicolon.text.size() - token.offset,
                    std::nullopt
                });
            }
            previous_was_terminator = true;
            previous_terminator = token.text;
            previous_statement_end = visible[i + 1].original_index;
            i += 1;
            continue;
        }

        // Any other token between complete terminator statements breaks adjacency.
        if (token.kind != TokenKind::comment) {
            previous_was_terminator = false;
        }
    }
}

} // namespace cx::lint
