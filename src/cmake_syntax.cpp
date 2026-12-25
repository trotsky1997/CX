// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cctype>
namespace cx::migration::cmake {
bool ident(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
void expect(const Strings &args, size_t count, const Location &at, const string &cmd) {
    if (args.size() < count)
        at.error(cmd + " needs at least " + std::to_string(count) + " arguments", "syntax");
}
Strings slice(const Strings &v, size_t b, size_t e) {
    e = std::min(e, v.size());
    if (b >= e)
        return {};
    return Strings(v.begin() + b, v.begin() + e);
}
void replace_all(string &s, std::string_view needle, std::string_view replacement) {
    if (needle.empty())
        return;
    string out;
    size_t off = 0;
    for (;;) {
        auto i = s.find(needle, off);
        if (i == string::npos)
            break;
        out.append(s, off, i - off);
        out.append(replacement);
        off = i + needle.size();
        if (out.size() > 16 * 1024 * 1024)
            fail("migration-limit", "substitution exceeds size limit");
    }
    if (off) {
        out.append(s, off);
        s = std::move(out);
    }
}
Strings list(const string &s, bool empty) {
    Strings r;
    int bracket = 0, generator = 0;
    string value;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size() && s[i + 1] == ';') {
            value += ';';
            ++i;
            continue;
        }
        if (c == '[')
            ++bracket;
        if (c == ']' && bracket)
            --bracket;
        if (c == '$' && i + 1 < s.size() && s[i + 1] == '<')
            ++generator;
        if (c == '>' && generator)
            --generator;
        if (c == ';' && !bracket && !generator) {
            if (empty || !value.empty())
                r.push_back(value);
            value.clear();
        } else
            value += c;
    }
    if (empty || !value.empty())
        r.push_back(value);
    return r;
}
void apply_test_labels(Test &test, const string &value, bool append) {
    auto labels = list(value);
    if (append) extend(test.labels, labels);
    else test.labels = std::move(labels);
}
namespace {
class Parser {
    const string &src;
    size_t off = 0;
    Location here;
    char peek(size_t i = 0) const { return off + i < src.size() ? src[off + i] : 0; }
    char take() {
        if (!peek())
            here.error("unexpected end of input", "syntax");
        char c = src[off++];
        if (c == '\n') {
            ++here.line;
            here.column = 1;
        } else
            ++here.column;
        return c;
    }
    size_t bracket() {
        if (peek() != '[')
            return 0;
        size_t n = 1;
        while (peek(n) == '=')
            ++n;
        return peek(n) == '[' ? n + 1 : 0;
    }
    string block(size_t n) {
        auto start = here;
        for (size_t i = 0; i < n; ++i)
            take();
        if (peek() == '\n')
            take();
        string delimiter = "]" + string(n - 2, '=') + "]";
        auto end = src.find(delimiter, off);
        if (end == string::npos)
            start.error("unterminated bracket argument", "syntax");
        auto body = src.substr(off, end - off);
        while (off < end + n)
            take();
        return body;
    }
    void skip() {
        for (;;) {
            while (std::isspace(static_cast<unsigned char>(peek())))
                take();
            if (peek() != '#')
                break;
            take();
            if (auto n = bracket())
                block(n);
            else
                while (peek() && peek() != '\n')
                    take();
        }
    }
    Argument arg() {
        Argument token;
        token.at = here;
        if (auto n = bracket()) {
            token.form = Form::bracket;
            token.text = block(n);
            return token;
        }
        bool quoted = peek() == '"', inner = false;
        if (quoted) {
            take();
            token.form = Form::quoted;
        }
        while (peek()) {
            char c = peek();
            if (quoted && c == '"') {
                take();
                return token;
            }
            if (!quoted && !inner &&
                (c == '(' || c == ')' || c == '#' || std::isspace(static_cast<unsigned char>(c))))
                break;
            if (!quoted && c == '"')
                inner = !inner;
            take();
            if (c != '\\') {
                token.text += c;
                continue;
            }
            if (!peek())
                here.error("incomplete escape", "syntax");
            c = take();
            if (c == '\n')
                continue;
            if (c == 'n')
                token.text += '\n';
            else if (c == 'r')
                token.text += '\r';
            else if (c == 't')
                token.text += '\t';
            else if (c == '$')
                token.text += '\x1d';
            else if (c == ';')
                token.text += "\\;";
            else if (ident(c))
                here.error("invalid escape in CMake argument", "syntax");
            else
                token.text += c;
        }
        if (quoted || inner)
            token.at.error("unterminated quoted argument", "syntax");
        return token;
    }
    Command command() {
        Command c;
        c.at = here;
        while (ident(peek()))
            c.name += take();
        c.name = lower(c.name);
        if (c.name.empty() || std::isdigit(static_cast<unsigned char>(c.name[0])))
            here.error("expected command name", "syntax");
        skip();
        if (peek() != '(')
            here.error("expected '(' after " + c.name, "syntax");
        take();
        int depth = 0;
        for (;;) {
            skip();
            if (!peek())
                c.at.error("unterminated " + c.name + " invocation", "syntax");
            if (c.args.size() >= 250000)
                here.error("too many arguments", "limit");
            if (peek() == '(' || peek() == ')') {
                auto origin = here;
                char paren = take();
                if (paren == ')' && !depth)
                    break;
                depth += paren == '(' ? 1 : -1;
                if (depth > 128)
                    origin.error("condition nesting limit", "limit");
                c.args.push_back({string(1, paren), Form::raw, origin});
            } else
                c.args.push_back(arg());
        }
        return c;
    }

  public:
    Parser(const string &s, const string &name) : src(s), here{name} {}
    Code all() {
        Code code;
        struct Frame {
            size_t start, last;
            bool alternate = false;
        };
        std::vector<Frame> open;
        while (true) {
            skip();
            if (!peek())
                break;
            size_t n = code.size();
            auto c = command();
            if (n >= 200000 || open.size() >= 128)
                c.at.error("CMake syntax limit", "limit");
            c.end = c.next = n + 1;
            auto &op = c.name;
            if (op == "if" || op == "foreach" || op == "function" || op == "macro" ||
                op == "while" || op == "block")
                open.push_back({n, n});
            else if (op == "else" || op == "elseif") {
                if (open.empty() || code[open.back().start].name != "if" || open.back().alternate)
                    c.at.error("misplaced " + op, "syntax");
                auto &f = open.back();
                code[f.last].next = n;
                f.last = n;
                f.alternate = op == "else";
            } else if (op == "endif" || op == "endforeach" || op == "endfunction" ||
                       op == "endmacro" || op == "endwhile" || op == "endblock") {
                if (open.empty() || "end" + code[open.back().start].name != op)
                    c.at.error("mismatched " + op, "syntax");
                auto f = open.back();
                open.pop_back();
                code[f.start].end = n;
                code[f.last].next = n;
            }
            code.push_back(std::move(c));
        }
        if (!open.empty())
            code[open.back().start].at.error("unterminated " + code[open.back().start].name,
                                             "syntax");
        return code;
    }
};
} // namespace
Code parse(const string &text, const string &name) {
    // The parser's peek() uses zero to represent end of input. Its public
    // bytes-to-IR boundary must reject an actual NUL rather than treating a
    // prefix as a complete program, including when called without Context.
    if (const auto offset = text.find('\0'); offset != string::npos) {
        Location at{name};
        for (size_t i = 0; i < offset; ++i) {
            if (text[i] == '\n') {
                ++at.line;
                at.column = 1;
            } else ++at.column;
        }
        at.error("NUL in CMake input", "syntax");
    }
    return Parser(text, name).all();
}
string Scope::value(const string &key, const string &fallback) const {
    auto it = vars.find(key);
    return it == vars.end() ? fallback : it->second;
}
void Scope::put(const string &key, const string &value) {
    if (value.size() > 8 * 1024 * 1024 || vars.size() > 100000)
        fail("migration-limit", "CMake variable exceeds limit");
    vars[key] = value;
}
void Properties::add(const string &key, const Strings &values_, const Location &at, const Path &dir,
                     bool before) {
    auto &to = values[key];
    Pieces group;
    for (auto &item : values_)
        if (!item.empty())
            group.push_back({item, at, dir});
    if (group.size() + to.size() > 200000)
        at.error("property list exceeds limit", "limit");
    to.insert(before ? to.begin() : to.end(), group.begin(), group.end());
}
void Properties::append(const Properties &other) {
    for (auto &[k, v] : other.values) {
        auto &dst = values[k];
        dst.insert(dst.end(), v.begin(), v.end());
    }
}
const Pieces &Properties::get(const string &key) const {
    static const Pieces none;
    auto it = values.find(key);
    return it == values.end() ? none : it->second;
}
} // namespace cx::migration::cmake
