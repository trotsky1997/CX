// SPDX-License-Identifier: Apache-2.0
#include "catalog_bcr_module_deps.hpp"

#include <cctype>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

struct Position {
    std::size_t offset;
    std::size_t line;
    std::size_t column;
};

enum class Kind { identifier, quoted, symbol, invalid };

struct Token {
    Kind kind;
    string value;
    Position start;
    std::size_t end_line;
};

Json position_json(const Position& p, const string& path) {
    return {{"path", path}, {"offset", p.offset},
            {"line", p.line}, {"column", p.column}};
}

bool identifier_start(char c) {
    const auto u = static_cast<unsigned char>(c);
    return c == '_' || (u < 128 && std::isalpha(u));
}

bool identifier_part(char c) {
    const auto u = static_cast<unsigned char>(c);
    return identifier_start(c) || (u < 128 && std::isdigit(u));
}

// Lex strings and comments before looking for calls, so text inside them
// cannot be mistaken for a declaration. Unsupported escapes remain invalid
// literal tokens while still consuming the entire quoted string.
std::vector<Token> tokenize(const string& text) {
    std::vector<Token> tokens;
    std::size_t i = 0, line = 1, column = 1;
    auto advance = [&]() {
        const char c = text[i++];
        if (c == '\n') { ++line; column = 1; }
        else { ++column; }
        return c;
    };
    while (i < text.size()) {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            advance();
            continue;
        }
        if (c == '#') {
            while (i < text.size() && text[i] != '\n') advance();
            continue;
        }
        const Position start{i, line, column};
        if (identifier_start(c)) {
            advance();
            while (i < text.size() && identifier_part(text[i])) advance();
            tokens.push_back({Kind::identifier, text.substr(start.offset, i - start.offset), start, line});
            continue;
        }
        if (c == '\'' || c == '"') {
            const char quote = advance();
            const bool triple = i + 1 < text.size() && text[i] == quote && text[i + 1] == quote;
            if (triple) { advance(); advance(); }
            bool valid = !triple, closed = false;
            string value;
            while (i < text.size()) {
                if (text[i] == quote) {
                    if (!triple) { advance(); closed = true; break; }
                    if (i + 2 < text.size() && text[i + 1] == quote && text[i + 2] == quote) {
                        advance(); advance(); advance(); closed = true; break;
                    }
                }
                if (!triple && (text[i] == '\n' || text[i] == '\r')) break;
                char ch = advance();
                if (ch != '\\') { value += ch; continue; }
                if (i == text.size()) { valid = false; break; }
                ch = advance();
                switch (ch) {
                    case '\\': value += '\\'; break;
                    case '\'': value += '\''; break;
                    case '"': value += '"'; break;
                    case 'n': value += '\n'; break;
                    case 'r': value += '\r'; break;
                    case 't': value += '\t'; break;
                    default: valid = false; break;
                }
            }
            tokens.push_back({valid && closed ? Kind::quoted : Kind::invalid,
                              std::move(value), start, line});
            continue;
        }
        advance();
        tokens.push_back({Kind::symbol, string(1, c), start, line});
    }
    return tokens;
}

bool symbol(const Token& t, char c) {
    return t.kind == Kind::symbol && t.value.size() == 1 && t.value[0] == c;
}

char closing(char c) {
    switch (c) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        default: return '\0';
    }
}

bool is_close(char c) { return c == ')' || c == ']' || c == '}'; }

// Locate the matching delimiter, respecting nested expressions and strings.
bool call_end(const std::vector<Token>& tokens, std::size_t open, std::size_t& end) {
    std::vector<char> stack{')'};
    for (std::size_t i = open + 1; i < tokens.size(); ++i) {
        const auto& t = tokens[i];
        if (t.kind != Kind::symbol) continue;
        const char c = t.value[0];
        const char close = closing(c);
        if (close) stack.push_back(close);
        else if (is_close(c)) {
            if (stack.back() != c) return false;
            stack.pop_back();
            if (stack.empty()) { end = i; return true; }
        }
    }
    return false;
}

// Accept only named arguments with a single literal value. This also rejects
// splats, concatenations, calls, and unknown fields without guessing values.
bool parse_args(const std::vector<Token>& tokens, std::size_t open,
                std::size_t end, Json& dep) {
    bool name = false, version = false, repo = false, dev = false;
    std::size_t i = open + 1;
    while (i < end) {
        if (i + 2 >= end || tokens[i].kind != Kind::identifier ||
            !symbol(tokens[i + 1], '=')) return false;
        const string key = tokens[i].value;
        const Token& value = tokens[i + 2];
        if (key == "name") {
            if (name || value.kind != Kind::quoted || value.value.empty()) return false;
            name = true;
            dep["name"] = value.value;
        } else if (key == "version") {
            if (version || value.kind != Kind::quoted) return false;
            version = true;
            dep["requirement"] = value.value;
        } else if (key == "repo_name") {
            if (repo || (value.kind != Kind::quoted &&
                !(value.kind == Kind::identifier && value.value == "None"))) return false;
            repo = true;
            if (value.kind == Kind::quoted) dep["repo_name"] = value.value;
            else dep["repo_name"] = nullptr;
        } else if (key == "dev_dependency") {
            if (dev || value.kind != Kind::identifier ||
                (value.value != "True" && value.value != "False")) return false;
            dev = true;
            dep["dev_dependency"] = value.value == "True";
        } else return false;
        i += 3;
        if (i < end) {
            if (!symbol(tokens[i], ',')) return false;
            ++i;
        }
    }
    return name;
}

} // namespace

BcrModuleDeps parse_bcr_module_deps(const string& text, const string& path) {
    BcrModuleDeps result;
    const auto tokens = tokenize(text);
    std::vector<char> nesting;
    auto issue = [&](const Token& t, const string& code, const string& message) {
        result.issues.push_back({{"code", code}, {"message", message},
                                 {"source", position_json(t.start, path)}});
    };
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const Token& t = tokens[i];
        if (t.kind == Kind::identifier && t.value == "bazel_dep" &&
            i + 1 < tokens.size() && symbol(tokens[i + 1], '(')) {
            std::size_t end = 0;
            if (!call_end(tokens, i + 1, end)) {
                issue(t, "invalid_call", "Unterminated or mismatched bazel_dep call");
            } else {
                // Require a standalone, unindented statement. Calls inside
                // expressions or blocks may be conditional or computed.
                const bool previous_continuation = i > 0 && symbol(tokens[i - 1], '\\');
                const bool same_line_before = i > 0 && tokens[i - 1].end_line == t.start.line;
                const bool same_line_after = end + 1 < tokens.size() &&
                    tokens[end + 1].start.line == tokens[end].end_line;
                if (!nesting.empty() || t.start.column != 1 || previous_continuation ||
                    same_line_before || same_line_after) {
                    issue(t, "dynamic_context", "bazel_dep is not a standalone top-level declaration");
                } else {
                    Json dep = {{"requirement", ""}, {"role", "build"},
                                {"repo_name", nullptr}, {"dev_dependency", false}};
                    if (!parse_args(tokens, i + 1, end, dep)) {
                        issue(t, "unsupported_arguments", "bazel_dep requires a literal name and supported literal named arguments");
                    } else {
                        dep["source"] = position_json(t.start, path);
                        result.dependencies.push_back(std::move(dep));
                    }
                }
            }
        }
        if (t.kind == Kind::symbol) {
            const char c = t.value[0];
            const char close = closing(c);
            if (close) nesting.push_back(close);
            else if (is_close(c) && !nesting.empty()) {
                if (nesting.back() == c) nesting.pop_back();
                else nesting.clear();
            }
        }
    }
    return result;
}

} // namespace cx::upstream_native
