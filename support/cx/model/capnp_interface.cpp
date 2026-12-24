#include "capnp_interface.hpp"

#include <charconv>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>

namespace cx::model::capnp::interface_model {
namespace {

struct Token {
    std::string text;
    Location location;
    enum class Kind { identifier, number, string, symbol, end } kind = Kind::end;
};

class Parser {
public:
    Parser(std::string_view source, ParseLimits limits) : source_(source), limits_(limits) {}

    std::expected<Document, Error> run() {
        if (source_.size() > limits_.max_bytes)
            return fail<Document>({0, 1, 1}, "source exceeds the configured byte limit");
        if (auto error = lex()) return std::unexpected(*error);
        if (peek().kind == Token::Kind::end)
            return fail<Document>(peek().location, "expected a file ID declaration");
        if (!accept("@")) return fail<Document>(peek().location, "expected file ID declaration '@0x...;'");
        Token id_token = take();
        if (id_token.kind != Token::Kind::number)
            return fail<Document>(id_token.location, "expected numeric file ID after '@'");
        auto id = parse_integer(id_token, true);
        if (!id) return std::unexpected(id.error());
        if (!expect(";")) return std::unexpected(error_);

        Document document;
        document.file_id = *id;
        std::unordered_set<std::string> aliases;
        while (accept("using")) {
            Token using_token = tokens_[cursor_ - 1];
            auto alias = require_identifier("expected import alias after 'using'");
            if (!alias) return std::unexpected(alias.error());
            std::string alias_name(alias->text);
            if (!aliases.insert(alias_name).second)
                return fail<Document>(alias->location, "duplicate import alias '" + alias_name + "'");
            if (!expect("=")) return std::unexpected(error_);
            if (!accept("import")) return fail<Document>(peek().location, "expected 'import' after '='");
            if (peek().kind != Token::Kind::string)
                return fail<Document>(peek().location, "expected quoted import path");
            Token path = take();
            if (path.text.empty() || path.text.front() == '\\' ||
                (path.text.size() > 1 && ((path.text[0] >= 'A' && path.text[0] <= 'Z') ||
                                          (path.text[0] >= 'a' && path.text[0] <= 'z')) && path.text[1] == ':'))
                return fail<Document>(path.location, "invalid schema import path");
            if (!expect(";")) return std::unexpected(error_);
            document.imports.push_back({std::move(alias_name), std::move(path.text), using_token.location});
        }

        if (!accept("interface"))
            return fail<Document>(peek().location, "expected standalone interface declaration");
        auto name = require_identifier("expected interface name");
        if (!name) return std::unexpected(name.error());
        document.declaration.name = name->text;
        document.declaration.location = name->location;

        if (accept("extends")) {
            if (!expect("(")) return std::unexpected(error_);
            do {
                auto base = parse_qualified_name();
                if (!base) return std::unexpected(base.error());
                document.declaration.extends.push_back(std::move(*base));
            } while (accept(","));
            if (!expect(")")) return std::unexpected(error_);
        }
        if (!expect("{")) return std::unexpected(error_);
        std::unordered_set<std::uint16_t> ordinals;
        while (!accept("}")) {
            if (peek().kind == Token::Kind::end)
                return fail<Document>(peek().location, "expected '}' to close interface");
            if (peek().text == "$" || peek().text == "annotation")
                return fail<Document>(peek().location, "annotations are unsupported in this interface subset");
            auto method_name = require_identifier("expected method name");
            if (!method_name) return std::unexpected(method_name.error());
            Method method;
            method.name = method_name->text;
            method.location = method_name->location;
            if (!expect("@")) return std::unexpected(error_);
            Token ordinal_token = take();
            if (ordinal_token.kind != Token::Kind::number)
                return fail<Document>(ordinal_token.location, "expected numeric method ordinal after '@'");
            auto ordinal = parse_integer(ordinal_token, false);
            if (!ordinal) return std::unexpected(ordinal.error());
            if (*ordinal > std::numeric_limits<std::uint16_t>::max())
                return fail<Document>(ordinal_token.location, "method ordinal exceeds 65535");
            method.ordinal = static_cast<std::uint16_t>(*ordinal);
            if (!ordinals.insert(method.ordinal).second)
                return fail<Document>(ordinal_token.location, "duplicate method ordinal " + std::to_string(method.ordinal));
            auto parameters = parse_parameters();
            if (!parameters) return std::unexpected(parameters.error());
            method.parameters = std::move(*parameters);
            if (!accept("->")) return fail<Document>(peek().location, "expected '->' result list after method parameters");
            auto results = parse_parameters();
            if (!results) return std::unexpected(results.error());
            method.results = std::move(*results);
            if (peek().text == "$" || peek().text == "@")
                return fail<Document>(peek().location, "method annotations are unsupported in this interface subset");
            if (!expect(";")) return std::unexpected(error_);
            document.declaration.methods.push_back(std::move(method));
        }
        if (peek().kind != Token::Kind::end)
            return fail<Document>(peek().location, "unsupported trailing declaration after interface");
        return document;
    }

private:
    std::string_view source_;
    ParseLimits limits_;
    std::vector<Token> tokens_;
    std::size_t cursor_ = 0;
    Error error_{};

    template<class T> std::expected<T, Error> fail(Location location, std::string message) {
        return std::unexpected(Error{location, std::move(message)});
    }
    Token const& peek() const { return tokens_[cursor_]; }
    Token take() { return tokens_[cursor_++]; }
    bool accept(std::string_view text) {
        if (peek().text != text) return false;
        ++cursor_;
        return true;
    }
    bool expect(std::string_view text) {
        if (accept(text)) return true;
        error_ = {peek().location, "expected '" + std::string(text) + "'"};
        return false;
    }
    std::expected<Token, Error> require_identifier(std::string message) {
        if (peek().kind != Token::Kind::identifier)
            return std::unexpected(Error{peek().location, std::move(message)});
        return take();
    }
    std::expected<std::uint64_t, Error> parse_integer(Token const& token, bool file_id) {
        std::string_view text = token.text;
        int base = 10;
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            base = 16;
            text.remove_prefix(2);
        } else if (file_id) {
            return fail<std::uint64_t>(token.location, "file ID must use hexadecimal form 0x...");
        }
        std::uint64_t value = 0;
        auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value, base);
        if (ec != std::errc{} || end != text.data() + text.size())
            return fail<std::uint64_t>(token.location, "numeric value is invalid or out of range");
        return value;
    }
    std::expected<std::string, Error> parse_qualified_name() {
        auto first = require_identifier("expected type name");
        if (!first) return std::unexpected(first.error());
        std::string name = first->text;
        while (peek().text == "." || peek().text == "::") {
            std::string separator = take().text;
            auto part = require_identifier("expected name after namespace separator");
            if (!part) return std::unexpected(part.error());
            name += separator + part->text;
        }
        return name;
    }
    std::expected<Type, Error> parse_type(std::size_t depth) {
        if (depth > limits_.max_depth)
            return fail<Type>(peek().location, "type nesting exceeds the configured depth limit");
        if (peek().text == "<")
            return fail<Type>(peek().location, "generic type syntax is unsupported; use Cap'n Proto List(T) syntax");
        auto name = parse_qualified_name();
        if (!name) return std::unexpected(name.error());
        Type type{std::move(*name), {}};
        if (type.name == "List") {
            if (!expect("(")) return std::unexpected(error_);
            auto item = parse_type(depth + 1);
            if (!item) return std::unexpected(item.error());
            type.arguments.push_back(std::move(*item));
            if (!expect(")")) return std::unexpected(error_);
        } else if (peek().text == "(" || peek().text == "<") {
            return fail<Type>(peek().location, "type arguments are only supported for List(T)");
        }
        return type;
    }
    std::expected<std::vector<Parameter>, Error> parse_parameters() {
        if (!expect("(")) return std::unexpected(error_);
        std::vector<Parameter> parameters;
        if (accept(")")) return parameters;
        for (;;) {
            if (peek().text == "@" || peek().text == "$")
                return fail<std::vector<Parameter>>(peek().location, "parameter annotations and ordinals are unsupported");
            auto name = require_identifier("expected parameter name");
            if (!name) return std::unexpected(name.error());
            if (!expect(":")) return std::unexpected(error_);
            auto type = parse_type(0);
            if (!type) return std::unexpected(type.error());
            parameters.push_back({name->text, std::move(*type), name->location});
            if (!accept(",")) break;
        }
        if (!expect(")")) return std::unexpected(error_);
        return parameters;
    }
    std::optional<Error> lex() {
        std::size_t i = 0, line = 1, column = 1;
        auto advance = [&] { if (source_[i++] == '\n') { ++line; column = 1; } else ++column; };
        while (i < source_.size()) {
            unsigned char c = static_cast<unsigned char>(source_[i]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { advance(); continue; }
            if (c == '#') { while (i < source_.size() && source_[i] != '\n') advance(); continue; }
            Location location{i, line, column};
            std::size_t start = i;
            Token::Kind kind;
            if (c == '"') {
                advance();
                std::string value;
                bool closed = false;
                while (i < source_.size()) {
                    char ch = source_[i];
                    if (ch == '"') { advance(); closed = true; break; }
                    if (ch == '\n' || ch == '\r') return Error{location, "newline in quoted import path"};
                    if (ch == '\\') {
                        advance();
                        if (i == source_.size()) return Error{location, "unterminated string escape"};
                        char escaped = source_[i];
                        switch (escaped) {
                        case '\\': value += '\\'; break;
                        case '"': value += '"'; break;
                        case 'n': value += '\n'; break;
                        case 'r': value += '\r'; break;
                        case 't': value += '\t'; break;
                        default: return Error{{i, line, column}, "unsupported import path escape"};
                        }
                        advance();
                    } else { value += ch; advance(); }
                }
                if (!closed) return Error{location, "unterminated quoted import path"};
                tokens_.push_back({std::move(value), location, Token::Kind::string});
            } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_') {
                kind = Token::Kind::identifier;
                do { advance(); if (i == source_.size()) break; c = static_cast<unsigned char>(source_[i]); }
                while ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
                tokens_.push_back({std::string(source_.substr(start, i - start)), location, kind});
            } else if (c >= '0' && c <= '9') {
                kind = Token::Kind::number;
                do { advance(); if (i == source_.size()) break; c = static_cast<unsigned char>(source_[i]); }
                while ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'x' || c == 'X');
                tokens_.push_back({std::string(source_.substr(start, i - start)), location, kind});
            } else {
                kind = Token::Kind::symbol;
                if (i + 1 < source_.size() && (source_.substr(i, 2) == "->" || source_.substr(i, 2) == "::")) { advance(); advance(); }
                else advance();
                tokens_.push_back({std::string(source_.substr(start, i - start)), location, kind});
            }
            if (tokens_.size() > limits_.max_tokens)
                return Error{location, "source exceeds the configured token limit"};
        }
        tokens_.push_back({{}, {source_.size(), line, column}, Token::Kind::end});
        return std::nullopt;
    }
};

} // namespace

std::expected<Document, Error> parse(std::string_view source, ParseLimits limits) {
    return Parser(source, limits).run();
}

} // namespace cx::model::capnp::interface_model
