#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {

enum class TokenKind { identifier, number, literal, punctuation, comment, directive };

struct Token {
    TokenKind kind;
    std::size_t offset;
    std::string_view text;
};

struct Edit {
    std::size_t offset;
    std::size_t length;
    std::string replacement;
};

enum class Severity { note, warning, error };

struct Finding {
    std::string rule;
    std::string message;
    Severity severity = Severity::warning;
    std::size_t offset = 0;
    std::size_t length = 0;
    std::optional<Edit> edit;
};

struct Lexed {
    std::vector<Token> tokens;
    std::optional<Finding> error;
};

// Tokens borrow the original byte buffer. Keep it alive for the entire analysis.
// Directives, comments and literals are opaque tokens with their original spelling.
Lexed lex(std::string_view source);

struct Rule {
    std::string_view id;
    std::string_view description;
    bool supports_fix;
};

std::span<const Rule> rules() noexcept;
bool selected(std::string_view id, std::string_view expression);

// A complete but conservative source pass. Findings use byte offsets.
std::vector<Finding> analyze(std::string_view source, std::string_view selection = {},
                             bool safe_only = false);
void style_rules(std::string_view source, std::span<const Token> tokens,
                 std::vector<Finding>& output);
void arithmetic_rules(std::span<const Token> tokens, std::vector<Finding>& output);
void control_rules(std::string_view source, std::span<const Token> tokens, std::vector<Finding>& output);
void local_rules(std::span<const Token> tokens, std::vector<Finding>& output);

// Conflicting or out-of-range edits are rejected as a single set.
std::optional<std::string> apply_edits(std::string_view source, std::span<const Edit> edits,
                                       std::string& error);

std::string_view severity_name(Severity severity) noexcept;

} // namespace cx::lint
