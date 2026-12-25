// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_constants.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

using Failure = std::unexpected<ConstantError>;

Failure fail(ConstantErrorCode code, Location location, std::string message) {
    return std::unexpected(ConstantError{code, location, std::move(message)});
}

bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool digit(char c) { return c >= '0' && c <= '9'; }
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

struct Token {
    std::string_view text;
    Location location;
    std::size_t end;
};

ConstantResult<std::vector<Token>> tokenize(std::string_view source, ParseLimits limits) {
    Location pos;
    if (source.size() > limits.max_bytes)
        return fail(ConstantErrorCode::limit, pos, "Source exceeds byte limit");
    std::vector<Token> tokens;
    auto advance = [&] {
        char c = source[pos.offset++];
        if (c == '\n') { ++pos.line; pos.column=1; }
        else ++pos.column;
    };
    while (pos.offset < source.size()) {
        char c = source[pos.offset];
        if (space(c)) { advance(); continue; }
        if (c == '#') {
            while (pos.offset < source.size() && source[pos.offset] != '\n') advance();
            continue;
        }
        if (c == '/' && pos.offset + 1 < source.size()) {
            if (source[pos.offset + 1] == '/') {
                while (pos.offset < source.size() && source[pos.offset] != '\n') advance();
                continue;
            }
            if (source[pos.offset + 1] == '*') {
                const auto comment_start = pos;
                advance();
                advance();
                bool closed = false;
                while (pos.offset < source.size()) {
                    if (source[pos.offset] == '*' && pos.offset + 1 < source.size() &&
                        source[pos.offset + 1] == '/') {
                        advance();
                        advance();
                        closed = true;
                        break;
                    }
                    advance();
                }
                if (!closed)
                    return fail(ConstantErrorCode::syntax, comment_start, "Unterminated comment");
                continue;
            }
        }
        Location start = pos;
        if (c == '"' || c == '\'') {
            char quote=c;
            advance();
            bool closed=false;
            while (pos.offset < source.size()) {
                char next=source[pos.offset];
                advance();
                if (next == '\\') {
                    if (pos.offset == source.size()) break;
                    advance();
                } else if (next == quote) { closed=true; break; }
                else if (next == '\n' || next == '\r') break;
            }
            if (!closed) return fail(ConstantErrorCode::syntax, start, "Unterminated string");
        } else if (letter(c)) {
            do { advance(); } while (pos.offset < source.size() &&
                (letter(source[pos.offset]) || digit(source[pos.offset])));
        } else if (digit(c)) {
            // Keep numeric spelling together, including decimal exponents.
            advance();
            while (pos.offset < source.size()) {
                char n=source[pos.offset];
                if (letter(n) || digit(n) || n == '.') advance();
                else if ((n == '+' || n == '-') && pos.offset > start.offset &&
                         (source[pos.offset-1] == 'e' || source[pos.offset-1] == 'E') &&
                         !(pos.offset-start.offset >= 2 && source[start.offset] == '0' &&
                           (source[start.offset+1] == 'x' || source[start.offset+1] == 'X'))) advance();
                else break;
            }
        } else advance();
        if (tokens.size() >= limits.max_tokens)
            return fail(ConstantErrorCode::limit, start, "Token limit exceeded");
        tokens.push_back({source.substr(start.offset, pos.offset-start.offset), start, pos.offset});
    }
    tokens.push_back({{}, pos, pos.offset});
    return tokens;
}

bool identifier(const Token& token) {
    return !token.text.empty() && letter(token.text.front());
}
char closing(std::string_view s) {
    if (s == "(") return ')';
    if (s == "[") return ']';
    if (s == "{") return '}';
    return 0;
}
bool is_closing(std::string_view s) { return s == ")" || s == "]" || s == "}"; }

class Extractor {
    const std::vector<Token>& tokens;
    std::string_view source;
    ConstantOptions options;
    std::size_t i=0;

    const Token& current() const { return tokens[i]; }
    bool take(std::string_view text) {
        if (current().text != text) return false;
        ++i;
        return true;
    }
    ConstantResult<Type> type(std::size_t depth) {
        if (depth >= options.parse_limits.max_depth)
            return fail(ConstantErrorCode::limit, current().location, "Type depth exceeded");
        if (!identifier(current()))
            return fail(ConstantErrorCode::syntax, current().location, "Expected type name");
        Type result;
        result.name=current().text;
        ++i;
        while (take(".")) {
            if (!identifier(current()))
                return fail(ConstantErrorCode::syntax, current().location, "Expected qualified name");
            result.name += '.';
            result.name += current().text;
            ++i;
        }
        if (take("(")) {
            if (take(")"))
                return fail(ConstantErrorCode::syntax, tokens[i-1].location, "Empty type arguments");
            for (;;) {
                auto arg=type(depth+1);
                if (!arg) return std::unexpected(arg.error());
                result.arguments.push_back(std::move(*arg));
                if (take(")")) break;
                if (!take(","))
                    return fail(ConstantErrorCode::syntax, current().location, "Expected comma or closing parenthesis");
            }
        }
        return result;
    }
    ConstantResult<ConstantDeclaration> declaration() {
        ++i; // const
        if (!identifier(current()))
            return fail(ConstantErrorCode::syntax, current().location, "Expected constant name");
        ConstantDeclaration result;
        result.name=current().text;
        result.location=current().location;
        ++i;
        if (!take(":")) return fail(ConstantErrorCode::syntax, current().location, "Expected colon");
        auto parsed=type(0);
        if (!parsed) return std::unexpected(parsed.error());
        result.type=std::move(*parsed);
        if (!take("=")) return fail(ConstantErrorCode::syntax, current().location, "Expected equals sign");
        result.value_location=current().location;
        std::size_t start=i;
        std::vector<char> stack;
        while (!current().text.empty()) {
            auto s=current().text;
            if (s == ";" && stack.empty()) break;
            if (char end=closing(s)) {
                if (stack.size() >= options.max_value_depth)
                    return fail(ConstantErrorCode::limit, current().location, "Value depth exceeded");
                stack.push_back(end);
            } else if (is_closing(s)) {
                if (stack.empty() || s.front() != stack.back())
                    return fail(ConstantErrorCode::syntax, current().location, "Mismatched value delimiter");
                stack.pop_back();
            }
            ++i;
        }
        if (i == start) return fail(ConstantErrorCode::syntax, current().location, "Expected constant value");
        if (current().text.empty())
            return fail(ConstantErrorCode::syntax, current().location, "Unterminated constant declaration");
        result.source_value=source.substr(tokens[start].location.offset,
                                         tokens[i-1].end-tokens[start].location.offset);
        ++i; // semicolon
        return result;
    }
public:
    Extractor(const std::vector<Token>& t, std::string_view s, ConstantOptions o)
        : tokens(t), source(s), options(o) {}

    ConstantResult<ConstantDocument> run() {
        std::string stripped(source);
        ConstantDocument result;
        std::unordered_set<std::string> names;
        std::vector<char> nesting;
        while (!current().text.empty()) {
            if (nesting.empty() && current().text == "const") {
                if (result.constants.size() >= options.max_constants)
                    return fail(ConstantErrorCode::limit, current().location, "Constant count exceeded");
                std::size_t begin=current().location.offset;
                auto value=declaration();
                if (!value) return std::unexpected(value.error());
                if (!names.insert(value->name).second)
                    return fail(ConstantErrorCode::duplicate_name, value->location, "Duplicate constant name");
                std::size_t end=tokens[i-1].end;
                for (std::size_t j=begin; j<end; ++j)
                    if (stripped[j] != '\n' && stripped[j] != '\r') stripped[j]=' ';
                result.constants.push_back(std::move(*value));
                continue;
            }
            auto s=current().text;
            if (char end=closing(s)) {
                if (nesting.size() >= options.parse_limits.max_depth)
                    return fail(ConstantErrorCode::limit, current().location, "Schema depth exceeded");
                nesting.push_back(end);
            } else if (is_closing(s)) {
                if (nesting.empty() || nesting.back() != s.front())
                    return fail(ConstantErrorCode::syntax, current().location, "Mismatched schema delimiter");
                nesting.pop_back();
            }
            ++i;
        }
        if (!nesting.empty())
            return fail(ConstantErrorCode::syntax, current().location, "Unclosed schema delimiter");
        auto doc=parse(stripped, options.parse_limits);
        if (!doc) return fail(ConstantErrorCode::schema, doc.error().location, doc.error().message);
        auto collision=[&](const std::string& name) { return names.contains(name); };
        for (const auto& d : doc->declarations)
            if (collision(d.name)) {
                auto c=std::find_if(result.constants.begin(), result.constants.end(),
                    [&](const auto& v) { return v.name == d.name; });
                return fail(ConstantErrorCode::duplicate_name, c->location, "Constant conflicts with declaration");
            }
        for (const auto& d : doc->annotation_declarations)
            if (collision(d.name)) {
                auto c=std::find_if(result.constants.begin(), result.constants.end(),
                    [&](const auto& v) { return v.name == d.name; });
                return fail(ConstantErrorCode::duplicate_name, c->location, "Constant conflicts with annotation");
            }
        for (const auto& d : doc->imports)
            if (collision(d.alias)) {
                auto c=std::find_if(result.constants.begin(), result.constants.end(),
                    [&](const auto& v) { return v.name == d.alias; });
                return fail(ConstantErrorCode::duplicate_name, c->location, "Constant conflicts with import");
            }
        result.schema=std::move(*doc);
        return result;
    }
};

struct Primitive { std::string_view name; WireType kind; };
constexpr Primitive primitives[] = {
    {"Void",WireType::void_}, {"Bool",WireType::boolean},
    {"Int8",WireType::int8}, {"Int16",WireType::int16},
    {"Int32",WireType::int32}, {"Int64",WireType::int64},
    {"UInt8",WireType::uint8}, {"UInt16",WireType::uint16},
    {"UInt32",WireType::uint32}, {"UInt64",WireType::uint64},
    {"Float32",WireType::float32}, {"Float64",WireType::float64},
    {"Text",WireType::text}, {"Data",WireType::data}
};

std::string_view trim(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

// An enum reference is an identifier or dotted identifier sequence. Use
// the same comment/whitespace token rules as extraction, not raw spelling.
std::optional<std::string> enum_reference(std::string_view source) {
    auto tokens = tokenize(source, ParseLimits{});
    if (!tokens) return std::nullopt;
    std::string result;
    bool expected_name = true;
    for (const auto& token : *tokens) {
        if (token.text.empty()) break;
        if (expected_name) {
            if (!identifier(token)) return std::nullopt;
        } else if (token.text != ".") {
            return std::nullopt;
        }
        result += token.text;
        expected_name = !expected_name;
    }
    if (expected_name) return std::nullopt;
    return result;
}

struct Integer { bool negative; std::uint64_t magnitude; };
std::optional<Integer> integer(std::string_view s) {
    bool negative=false;
    if (!s.empty() && (s.front() == '-' || s.front() == '+')) {
        negative=s.front() == '-';
        s.remove_prefix(1);
    }
    int base=10;
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base=16;
        s.remove_prefix(2);
    }
    if (s.empty()) return {};
    std::uint64_t magnitude=0;
    auto [end, ec]=std::from_chars(s.data(), s.data()+s.size(), magnitude, base);
    if (ec != std::errc{} || end != s.data()+s.size()) return {};
    return Integer{negative, magnitude};
}

template<class T>
ConstantResult<ResolvedConstant> floating(const ConstantDeclaration& c, WireType kind, std::string_view s) {
    T value{};
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    auto [end, ec]=std::from_chars(s.data(), s.data()+s.size(), value, std::chars_format::general);
    if (s.empty() || ec != std::errc{} || end != s.data()+s.size() || !std::isfinite(value))
        return fail(ConstantErrorCode::invalid_value, c.value_location, "Invalid finite floating-point value");
    if constexpr (sizeof(T) == 4)
        return ResolvedConstant{kind, std::bit_cast<std::uint32_t>(value), {}};
    else return ResolvedConstant{kind, std::bit_cast<std::uint64_t>(value), {}};
}
} // namespace

ConstantResult<ConstantDocument> parse_constants(std::string_view source, ConstantOptions options) {
    auto tokens=tokenize(source, options.parse_limits);
    if (!tokens) return std::unexpected(tokens.error());
    return Extractor(*tokens, source, options).run();
}

ConstantResult<ResolvedConstant> resolve_constant(const ConstantDeclaration& c, const LayoutDocument& layout) {
    if (!c.type.arguments.empty())
        return fail(ConstantErrorCode::unsupported_type, c.location, "Parameterized constants are unsupported");
    auto s=trim(c.source_value);
    auto invalid=[&] { return fail(ConstantErrorCode::invalid_value, c.value_location, "Invalid constant value"); };
    WireType kind=WireType::void_;
    bool found=false;
    for (auto p : primitives) if (p.name == c.type.name) { kind=p.kind; found=true; break; }
    if (!found) {
        const EnumerationLayout* enumeration=nullptr;
        for (const auto& e : layout.enumerations)
            if (e.name == c.type.name) { enumeration=&e; break; }
        if (!enumeration) {
            for (const auto& structure : layout.structures)
                if (structure.name == c.type.name)
                    return fail(ConstantErrorCode::unsupported_type, c.location, "Struct constants are unsupported");
            return fail(ConstantErrorCode::unknown_type, c.location, "Unknown local constant type");
        }
        auto spelling = enum_reference(s);
        if (!spelling) return invalid();
        s = *spelling;
        auto prefix=std::string_view(enumeration->name);
        if (s.size() > prefix.size() && s.substr(0, prefix.size()) == prefix && s[prefix.size()] == '.')
            s.remove_prefix(prefix.size()+1);
        for (const auto& e : enumeration->enumerators)
            if (e.name == s) return ResolvedConstant{WireType::enumeration, e.ordinal, e.name};
        return invalid();
    }
    if (kind == WireType::text || kind == WireType::data)
        return fail(ConstantErrorCode::unsupported_type, c.location, "Pointer constants are unsupported");
    if (kind == WireType::void_) {
        if (s != "void") return invalid();
        return ResolvedConstant{kind, 0, {}};
    }
    if (kind == WireType::boolean) {
        if (s != "true" && s != "false") return invalid();
        return ResolvedConstant{kind, s == "true" ? 1u : 0u, {}};
    }
    if (kind == WireType::float32) return floating<float>(c, kind, s);
    if (kind == WireType::float64) return floating<double>(c, kind, s);
    unsigned width=0;
    bool signed_type=false;
    switch (kind) {
    case WireType::int8: width=8; signed_type=true; break;
    case WireType::int16: width=16; signed_type=true; break;
    case WireType::int32: width=32; signed_type=true; break;
    case WireType::int64: width=64; signed_type=true; break;
    case WireType::uint8: width=8; break;
    case WireType::uint16: width=16; break;
    case WireType::uint32: width=32; break;
    case WireType::uint64: width=64; break;
    default: return invalid();
    }
    auto n=integer(s);
    if (!n) return invalid();
    auto mask=width == 64 ? std::numeric_limits<std::uint64_t>::max() : (std::uint64_t{1} << width)-1;
    if (signed_type) {
        auto sign=std::uint64_t{1} << (width-1);
        if (n->magnitude > (n->negative ? sign : sign-1)) return invalid();
    } else if ((n->negative && n->magnitude != 0) || n->magnitude > mask) return invalid();
    auto bits=n->negative ? std::uint64_t{0}-n->magnitude : n->magnitude;
    return ResolvedConstant{kind, bits & mask, {}};
}

} // namespace cx::model::capnp::schema
