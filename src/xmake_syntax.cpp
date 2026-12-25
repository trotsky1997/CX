// SPDX-License-Identifier: Apache-2.0
#include "xmake_lua.hpp"
#include <cctype>
#include <cstdint>

namespace cx::migration::xmake {
void Node::add(Node node) {
    height = std::max(height, node.height + 1);
    if (height > 160)
        at.error("xmake.lua syntax tree is too deep", "limit");
    children.push_back(std::move(node));
}
namespace {
enum class Token { name, word, symbol, number, text, end };
struct Lexeme {
    Token type;
    Location at;
    string text;
    bool is(const string &s) const {
        return (type == Token::word || type == Token::symbol) && text == s;
    }
};
bool digit(char c) { return c >= '0' && c <= '9'; }
bool alpha(char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int hex(char c) {
    if (digit(c))
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
struct Lexer {
    const string &input;
    Location cursor;
    size_t pos = 0;
    char peek(size_t n = 0) const { return pos + n < input.size() ? input[pos + n] : '\0'; }
    char take() {
        if (!peek())
            cursor.error("unexpected end of Lua input", "syntax");
        char c = input[pos++];
        if (c == '\n') {
            ++cursor.line;
            cursor.column = 1;
        } else
            ++cursor.column;
        return c;
    }
    size_t bracket() const {
        if (peek() != '[')
            return 0;
        size_t n = 1;
        while (peek(n) == '=')
            ++n;
        return peek(n) == '[' ? n + 1 : 0;
    }
    string long_text(size_t width) {
        auto origin = cursor;
        if (width > 128)
            origin.error("Lua long bracket exceeds delimiter limit", "limit");
        auto end = "]" + string(width - 2, '=') + "]";
        for (size_t i = 0; i < width; ++i)
            take();
        if (peek() == '\n')
            take();
        auto start = pos;
        while (peek() && (peek() != ']' || input.compare(pos, width, end) != 0))
            take();
        if (!peek())
            origin.error("unclosed Lua long bracket", "syntax");
        auto value = input.substr(start, pos - start);
        for (size_t i = 0; i < width; ++i)
            take();
        return value;
    }
    string quoted() {
        auto origin = cursor;
        auto quote = take();
        string result;
        while (peek() != quote) {
            if (!peek() || peek() == '\n' || peek() == '\r')
                origin.error("unterminated Lua string", "syntax");
            char ch = take();
            if (ch != '\\') {
                result += ch;
                continue;
            }
            char code = take();
            if (code == 'z') {
                while (std::isspace(static_cast<unsigned char>(peek())))
                    take();
                continue;
            }
            if (code == 'u') {
                if (peek() != '{')
                    origin.error("malformed Lua Unicode escape", "syntax");
                take();
                if (hex(peek()) < 0)
                    origin.error("malformed Lua Unicode escape", "syntax");
                std::uint32_t cp = 0;
                while (hex(peek()) >= 0) {
                    cp = 16 * cp + static_cast<unsigned>(hex(take()));
                    if (cp > 0x10ffff)
                        origin.error("Unicode escape is outside the CX UTF-8 text subset", "unsupported");
                }
                if (peek() != '}')
                    origin.error("malformed Lua Unicode escape", "syntax");
                take();
                if (cp == 0 || (cp >= 0xd800 && cp <= 0xdfff))
                    origin.error("Unicode escape is outside the CX UTF-8 text subset", "unsupported");
                if (cp <= 0x7f) result += static_cast<char>(cp);
                else {
                    const int continuation = cp <= 0x7ff ? 1 : cp <= 0xffff ? 2 : 3;
                    const unsigned prefix = continuation == 1 ? 0xc0 : continuation == 2 ? 0xe0 : 0xf0;
                    result += static_cast<char>(prefix | (cp >> (6 * continuation)));
                    for (int i = continuation - 1; i >= 0; --i)
                        result += static_cast<char>(0x80 | ((cp >> (6 * i)) & 0x3f));
                }
                continue;
            }
            if (code == 'x' || digit(code)) {
                int v = 0;
                if (code == 'x') {
                    if (hex(peek()) < 0 || hex(peek(1)) < 0)
                        origin.error("malformed Lua hex escape", "syntax");
                    v = 16 * hex(take());
                    v += hex(take());
                } else {
                    v = code - '0';
                    for (int i = 0; i < 2 && digit(peek()); ++i)
                        v = v * 10 + take() - '0';
                }
                if (v < 1 || v > 127)
                    origin.error("use UTF-8 text and nonzero ASCII escapes", "syntax");
                result += static_cast<char>(v);
                continue;
            }
            constexpr std::string_view escapes = "abfnrtv\\\"'\n";
            auto index = escapes.find(code);
            if (index == string::npos)
                origin.error("invalid Lua escape", "syntax");
            result += "\a\b\f\n\r\t\v\\\"'\n"[index];
        }
        take();
        return result;
    }
    Lexeme next() {
        for (;;) {
            while (std::isspace(static_cast<unsigned char>(peek())))
                take();
            if (peek() == '-' && peek(1) == '-') {
                take();
                take();
                if (auto n = bracket()) {
                    long_text(n);
                    continue;
                }
            } else if (pos || peek() != '#' || peek(1) != '!')
                break;
            while (peek() && peek() != '\n')
                take();
        }
        auto at = cursor;
        auto begin = pos;
        auto c = peek();
        if (!c)
            return {Token::end, at, {}};
        if (c == '\'' || c == '"')
            return {Token::text, at, quoted()};
        if (auto n = bracket())
            return {Token::text, at, long_text(n)};
        if (alpha(c)) {
            while (alpha(peek()) || digit(peek()))
                take();
            static const std::set<string> reserved = {
                "and",      "break",  "do",   "else", "elseif", "end",  "false", "for",
                "function", "goto",   "if",   "in",   "local",  "nil",  "not",   "or",
                "repeat",   "return", "then", "true", "until",  "while"};
            auto id = input.substr(begin, pos - begin);
            if (id.size() > 512)
                at.error("Lua identifier exceeds length limit", "limit");
            return {reserved.contains(id) ? Token::word : Token::name, at, id};
        }
        if (digit(c) || (c == '.' && digit(peek(1)))) {
            if (c == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
                take();
                take();
                if (hex(peek()) < 0)
                    at.error("Lua hexadecimal literal requires a digit", "syntax");
                while (hex(peek()) >= 0)
                    take();
                // The static evaluator only supports integer hexadecimal
                // literals. Do not split a valid Lua hexadecimal float into
                // misleading unrelated tokens.
                if ((peek() == '.' && peek(1) != '.') || peek() == 'p' || peek() == 'P')
                    at.error("hexadecimal floating literals are unsupported in CX's xmake subset", "unsupported");
            } else {
                while (digit(peek()))
                    take();
                if (peek() == '.' && peek(1) != '.') {
                    take();
                    while (digit(peek()))
                        take();
                }
                if (peek() == 'e' || peek() == 'E') {
                    take();
                    if (peek() == '-' || peek() == '+')
                        take();
                    if (!digit(peek()))
                        at.error("Lua decimal exponent requires a digit", "syntax");
                    while (digit(peek()))
                        take();
                }
            }
            return {Token::number, at, input.substr(begin, pos - begin)};
        }
        for (string op : {"...", "..", "==", "~=", "<=", ">=", "//"})
            if (input.compare(pos, op.size(), op) == 0) {
                for (size_t i = 0; i < op.size(); ++i)
                    take();
                return {Token::symbol, at, op};
            }
        if (std::string_view("+-*/%^#<>=(){}[];:,.").find(c) == string::npos)
            at.error("unexpected character in xmake.lua", "syntax");
        return {Token::symbol, at, string(1, take())};
    }
};

class Parser {
    Context &ctx;
    Lexer lexer;
    Lexeme current, ahead;
    unsigned depth = 0;
    size_t count = 0;
    bool variadic = false;
    Lexeme take() {
        auto old = std::move(current);
        if (++count > 250000)
            old.at.error("xmake.lua token limit exceeded", "limit");
        ctx.tick(old.at, 1 + old.text.size() / 32);
        current = std::move(ahead);
        ahead = lexer.next();
        return old;
    }
    bool eat(const string &token) {
        if (!current.is(token))
            return false;
        take();
        return true;
    }
    void expect(const string &token) {
        if (!eat(token))
            current.at.error("expected '" + token + "' in xmake.lua", "syntax");
    }
    string name() {
        if (current.type != Token::name)
            current.at.error("expected a Lua identifier", "syntax");
        return take().text;
    }
    bool end_block() const {
        return current.type == Token::end || current.is("elseif") || current.is("else") ||
               current.is("end") || current.is("until");
    }
    void enter() {
        if (++depth > 96)
            current.at.error("Lua nesting limit exceeded", "limit");
    }
    void expression_list(Node &n) {
        do {
            n.add(expression());
        } while (eat(","));
    }
    Node function(Location at) {
        Node node(Tag::function, std::move(at));
        expect("(");
        if (!eat(")")) {
            do {
                if (eat("...")) {
                    node.names.emplace_back("...");
                    break;
                }
                node.names.push_back(name());
            } while (eat(","));
            expect(")");
        }
        auto outer = variadic;
        variadic = !node.names.empty() && node.names.back() == "...";
        node.add(block());
        variadic = outer;
        expect("end");
        return node;
    }
    Node table() {
        Node t(Tag::table, current.at);
        expect("{");
        while (!eat("}")) {
            if (current.is("[") || (current.type == Token::name && ahead.is("="))) {
                Node field(Tag::pair, current.at);
                if (eat("[")) {
                    field.add(expression());
                    expect("]");
                } else
                    field.add(Node(Tag::literal, field.at, name()));
                expect("=");
                field.add(expression());
                t.add(std::move(field));
            } else
                t.add(expression());
            if (!eat(",") && !eat(";")) {
                expect("}");
                break;
            }
        }
        return t;
    }

    Node primary() {
        auto at = current.at;
        if (eat("nil"))
            return Node(Tag::none, at);
        if (current.is("true") || current.is("false"))
            return Node(Tag::boolean, at, take().text);
        if (current.type == Token::number)
            return Node(Tag::number, at, take().text);
        if (current.type == Token::text)
            return Node(Tag::literal, at, take().text);
        if (current.is("{"))
            return table();
        if (eat("function"))
            return function(at);
        if (eat("...")) {
            if (!variadic)
                at.error("varargs outside a variadic function", "scope");
            return Node(Tag::varargs, at);
        }
        Node v(Tag::variable, at);
        if (eat("(")) {
            v = expression();
            expect(")");
        } else
            v.text = name();
        while (true) {
            if (current.is("[") || current.is(".")) {
                Node child(Tag::index, at);
                child.add(std::move(v));
                if (eat("[")) {
                    child.add(expression());
                    expect("]");
                } else {
                    take();
                    child.add(Node(Tag::literal, current.at, name()));
                }
                v = std::move(child);
            } else if (current.is("(") || current.is("{") || current.is(":") ||
                       current.type == Token::text) {
                Node call(Tag::call, at);
                if (eat(":")) {
                    call.tag = Tag::method;
                    call.text = name();
                }
                call.add(std::move(v));
                if (eat("(")) {
                    if (!eat(")")) {
                        expression_list(call);
                        expect(")");
                    }
                } else if (current.is("{")) {
                    enter();
                    call.add(table());
                    --depth;
                } else if (current.type == Token::text) {
                    auto s = take();
                    call.add(Node(Tag::literal, s.at, std::move(s.text)));
                } else
                    current.at.error("missing arguments after Lua method", "syntax");
                v = std::move(call);
            } else
                break;
        }
        return v;
    }
    Node expression(int min = 1) {
        enter();
        Node v(Tag::none, current.at);
        if (current.is("not") || current.is("-") || current.is("#")) {
            v.tag = Tag::unary;
            v.text = take().text;
            v.add(expression(7));
        } else
            v = primary();
        static const std::map<string, int> priority = {
            {"or", 1}, {"and", 2}, {"<", 3}, {"<=", 3}, {">", 3}, {">=", 3}, {"==", 3}, {"~=", 3},
            {"..", 4}, {"+", 5},   {"-", 5}, {"*", 6},  {"/", 6}, {"//", 6}, {"%", 6},  {"^", 8}};
        while (current.type == Token::word || current.type == Token::symbol) {
            auto i = priority.find(current.text);
            if (i == priority.end() || i->second < min)
                break;
            auto op = take();
            Node b(Tag::binary, op.at, op.text);
            b.add(std::move(v));
            b.add(expression(i->second + (op.text != ".." && op.text != "^")));
            v = std::move(b);
        }
        --depth;
        return v;
    }
    Node statement() {
        auto at = current.at;
        if (eat("if")) {
            Node n(Tag::condition, at);
            do {
                n.add(expression());
                expect("then");
                n.add(block());
            } while (eat("elseif"));
            if (eat("else"))
                n.add(block());
            expect("end");
            return n;
        }
        if (eat("for")) {
            Node n(Tag::iterator, at);
            n.names.push_back(name());
            if (eat("=")) {
                n.tag = Tag::numeric;
                n.add(expression());
                expect(",");
                n.add(expression());
                if (eat(","))
                    n.add(expression());
            } else {
                while (eat(","))
                    n.names.push_back(name());
                expect("in");
                n.add(expression());
            }
            expect("do");
            n.add(block());
            expect("end");
            return n;
        }
        if (eat("while")) {
            Node n(Tag::loop, at);
            n.add(expression());
            expect("do");
            n.add(block());
            expect("end");
            return n;
        }
        if (eat("repeat")) {
            Node n(Tag::repeat, at);
            n.add(block());
            expect("until");
            n.add(expression());
            return n;
        }
        if (eat("do")) {
            auto n = block();
            expect("end");
            return n;
        }
        if (eat("break"))
            return Node(Tag::stop, at);
        if (eat("return")) {
            Node n(Tag::leave, at);
            if (!end_block() && !current.is(";"))
                n.add(expression());
            eat(";");
            if (!end_block())
                current.at.error("expected end of block after Lua return", "syntax");
            return n;
        }
        bool local = eat("local");
        if (eat("function")) {
            Node n(Tag::define, at, name());
            if (local)
                n.names.emplace_back(n.text);
            n.add(function(at));
            return n;
        }
        if (local) {
            Node n(Tag::local, at);
            do {
                n.names.push_back(name());
            } while (eat(","));
            if (eat("="))
                expression_list(n);
            return n;
        }
        auto first = primary();
        if (first.tag == Tag::call || first.tag == Tag::method)
            return first;
        Node n(Tag::assign, at);
        Node lvalues(Tag::block, at);
        lvalues.add(std::move(first));
        while (eat(","))
            lvalues.add(primary());
        for (auto &l : lvalues.children)
            if (l.tag != Tag::variable && l.tag != Tag::index)
                l.at.error("invalid Lua assignment target", "syntax");
        expect("=");
        n.add(std::move(lvalues));
        expression_list(n);
        return n;
    }
    Node block() {
        enter();
        Node n(Tag::block, current.at);
        while (!end_block())
            if (!eat(";"))
                n.add(statement());
        --depth;
        return n;
    }

  public:
    Parser(Context &context, const string &file, const string &text)
        : ctx(context), lexer{text, Location{file}}, current(lexer.next()), ahead(lexer.next()) {}
    Node program() {
        auto n = block();
        if (current.type != Token::end)
            current.at.error("unmatched Lua block terminator", "syntax");
        return n;
    }
};
} // namespace
Node parse(const string &file, const string &text, Context &ctx) {
    return Parser(ctx, file, text).program();
}
} // namespace cx::migration::xmake
