// SPDX-License-Identifier: Apache-2.0
#include "doc_reference.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace cx::reference {
namespace {
using View = std::string_view;
bool letter(char c) {
    auto value = static_cast<unsigned char>(c);
    return c == '_' || std::isalpha(value) || value >= 128;
}
bool word(char c) { return letter(c) || std::isdigit(static_cast<unsigned char>(c)); }
struct Token {
    View value;
    size_t begin, end;
    int line, column;
    bool id() const { return !value.empty() && letter(value.front()); }
};
struct Comment {
    string text;
    int start = 0, end = 0;
    bool trailing = false;
};
struct Scope {
    string name;
    bool hidden = false, record = false, enumeration = false;
};
string clean_comment(View input) {
    string out;
    if (input.starts_with("/*") && input.ends_with("*/") && input.size() >= 4)
        input.remove_suffix(2);
    input.remove_prefix(2);
    std::istringstream stream{string(input)};
    string line;
    bool first = true;
    while (std::getline(stream, line)) {
        line = trim(line);
        if (first && (line.starts_with('!') || line.starts_with('/')))
            line.erase(0, 1);
        else if (line.starts_with('*'))
            line.erase(0, 1);
        if (first && line.starts_with('<'))
            line.erase(0, 1);
        if (!first)
            out += '\n';
        first = false;
        out += trim(line);
        if (out.size() >= 8192)
            break;
    }
    return trim(out);
}

// This scanner indexes written declarations without loading headers, expanding
// macros or evaluating preprocessing expressions. It deliberately skips bodies.
class Reader {
    Index &index;
    const string &file;
    View source;
    std::vector<Token> tokens;
    std::vector<Comment> comments;
    std::vector<Scope> stack;
    string module;
    size_t cursor = 0;
    int line = 1, column = 1;
    bool first = true;
    char at(size_t n) const { return n < source.size() ? source[n] : '\0'; }
    void advance(size_t until) {
        until = std::min(until, source.size());
        while (cursor < until) {
            char c = source[cursor++];
            if (c == '\n') {
                ++line;
                column = 1;
                first = true;
            } else {
                ++column;
                if (!std::isspace(static_cast<unsigned char>(c)))
                    first = false;
            }
        }
    }
    void comment(bool block) {
        auto begin = cursor;
        int start = line;
        bool trailing = !first;
        auto end = source.find(block ? "*/" : "\n", cursor + 2);
        advance(end == View::npos ? source.size() : end + (block ? 2 : 0));
        auto body = clean_comment(source.substr(begin, cursor - begin));
        if (!block && !trailing && !comments.empty() && !comments.back().trailing &&
            comments.back().end + 1 == line) {
            auto &entry = comments.back();
            if (entry.text.size() < 8192)
                entry.text += "\n" + body;
            entry.end = line;
        } else
            comments.push_back({std::move(body), start, line, trailing});
    }
    const Comment *doc(const Token &start, const Token &end) const {
        auto it = std::lower_bound(comments.begin(), comments.end(), start.line,
                                   [](const Comment &item, int n) { return item.end < n - 1; });
        for (; it != comments.end() && it->start <= end.line; ++it)
            if ((!it->trailing && it->end >= start.line - 1 && it->end <= start.line) ||
                (it->trailing && it->start == end.line))
                return &*it;
        return nullptr;
    }
    string prefix() const {
        string name;
        for (auto &context : stack)
            if (!context.name.empty()) {
                if (!name.empty())
                    name += "::";
                name += context.name;
            }
        return name;
    }
    void emit(const string &qualified, const string &kind, View signature, const Token &where,
              const Token &start, const Token &end) {
        if (!index.query.matches(qualified))
            return;
        auto comment = doc(start, end);
        auto body = comment ? trim(comment->text) : "";
        bool comment_only = index.request.source == "comment";
        if (comment_only && body.empty())
            return;
        Json metadata = {{"module", module}, {"extraction", "lexical"}};
        Json origin = {{"kind", comment_only ? "comment" : "declaration"},
                       {"file", file},
                       {"line", comment_only ? comment->start : where.line},
                       {"column", comment_only ? 1 : where.column},
                       {"endLine", comment_only ? comment->end : end.line}};
        if (!body.empty()) {
            metadata["commentLine"] = comment->start;
            metadata["commentEndLine"] = comment->end;
        }
        if (comment_only)
            metadata["declarationLine"] = where.line;
        index.add(qualified, kind, string(signature), body, std::move(origin), metadata);
    }
    void directive(std::vector<std::pair<bool, bool>> &branches, bool &disabled) {
        auto start = cursor;
        size_t end = cursor;
        do {
            end = source.find('\n', end + 1);
        } while (end != View::npos && end > start &&
                 (at(end - 1) == '\\' ||
                  (at(end - 1) == '\r' && end > start + 1 && at(end - 2) == '\\')));
        if (end == View::npos)
            end = source.size();
        auto i = start + 1;
        auto skip = [&]() {
            while (i < end && std::isspace(static_cast<unsigned char>(at(i))))
                ++i;
        };
        auto token = [&]() {
            skip();
            size_t k = i;
            while (i < end && word(at(i)))
                ++i;
            return source.substr(k, i - k);
        };
        auto key = token();
        skip();
        if (key == "if" || key == "ifdef" || key == "ifndef") {
            auto test = trim(string(source.substr(i, end - i)));
            bool inactive = key == "if" && (test == "0" || test == "false");
            bool active = key == "if" && (test == "1" || test == "true");
            branches.emplace_back(disabled, active);
            disabled = disabled || inactive;
        } else if (key == "endif" && !branches.empty()) {
            disabled = branches.back().first;
            branches.pop_back();
        } else if ((key == "else" || key == "elif") && !branches.empty()) {
            disabled = branches.back().first || branches.back().second;
        } else if (!disabled && key == "define") {
            auto offset = i;
            auto name = token();
            if (index.query.matches(name)) {
                Token macro{name, offset, i, line, column + static_cast<int>(offset - start)};
                emit(string(name), "Macro", source.substr(start, end - start), macro, macro, macro);
            }
        }
        advance(end);
    }
    size_t literal(size_t begin) const {
        size_t quote = begin;
        if (source.substr(quote, 2) == "u8")
            quote += 2;
        else if (at(quote) == 'u' || at(quote) == 'U' || at(quote) == 'L')
            ++quote;
        if (source.substr(quote, 2) == "R\"") {
            auto open = source.substr(quote + 2, 17).find('(');
            if (open == View::npos)
                return source.size();
            auto marker = ")" + string(source.substr(quote + 2, open)) + "\"";
            auto end = source.find(marker, quote + open + 3);
            return end == View::npos ? source.size() : end + marker.size();
        }
        auto c = at(quote);
        if (c != '\'' && c != '"')
            return begin;
        for (auto i = quote + 1; i < source.size(); ++i) {
            if (at(i) == '\\')
                ++i;
            else if (at(i) == c || at(i) == '\n')
                return i + 1;
        }
        return source.size();
    }
    void lex() {
        std::vector<std::pair<bool, bool>> branches;
        bool disabled = false;
        if (source.starts_with("\xef\xbb\xbf"))
            cursor = 3;
        while (cursor < source.size()) {
            if (tokens.size() + comments.size() > 250000 || branches.size() > 1024) {
                index.truncated = true;
                break;
            }
            auto c = at(cursor);
            if (std::isspace(static_cast<unsigned char>(c))) {
                advance(cursor + 1);
                continue;
            }
            if (first && c == '#') {
                directive(branches, disabled);
                continue;
            }
            if (disabled) {
                advance(source.find('\n', cursor));
                continue;
            }
            if (c == '/' && (at(cursor + 1) == '/' || at(cursor + 1) == '*')) {
                comment(at(cursor + 1) == '*');
                continue;
            }
            size_t end = literal(cursor);
            if (end == cursor) {
                ++end;
                if (word(c)) {
                    while (word(at(end)) || (std::isdigit(static_cast<unsigned char>(c)) &&
                                             at(end) == '\'' && word(at(end + 1))))
                        ++end;
                } else if (source.substr(cursor, 2) == "::" || source.substr(cursor, 2) == "->" ||
                           source.substr(cursor, 2) == "[[" || source.substr(cursor, 2) == "]]")
                    ++end;
            }
            tokens.push_back({source.substr(cursor, end - cursor), cursor, end, line, column});
            advance(end);
        }
    }

    View spelling(size_t i) const { return i < tokens.size() ? tokens[i].value : View{}; }
    size_t close(size_t open, size_t end, View right) const {
        int depth = 1;
        for (size_t i = open + 1; i < end; ++i) {
            if (spelling(i) == spelling(open))
                ++depth;
            if (spelling(i) == right && !--depth)
                return i + 1;
        }
        return end;
    }
    string combine(const string &scope, const string &name) const {
        return scope.empty() || name.starts_with(scope + "::") ? name : scope + "::" + name;
    }
    string qual(size_t at, size_t first, const string &word) const {
        string name = word;
        while (at >= first + 2 && spelling(at - 1) == "::") {
            size_t before = at - 2;
            if (spelling(before) == ">") {
                int depth = 1;
                while (before > first && depth) {
                    auto t = spelling(--before);
                    depth += t == ">" ? 1 : t == "<" ? -1 : 0;
                }
                if (before == first || depth)
                    break;
                --before;
            }
            if (!tokens[before].id())
                break;
            name = string(spelling(before)) + "::" + name;
            at = before;
        }
        return combine(prefix(), name);
    }
    Scope segment(size_t begin, size_t end, bool) {
        Scope hidden{"", true};
        if (begin >= end || end - begin > 4096)
            return hidden;
        auto first = begin;
        bool templated = false;
        while (first < end) {
            auto t = spelling(first);
            if (t == "export" || t == "inline")
                ++first;
            else if (t == "[[")
                first = close(first, end, "]]");
            else if (t == "template" && spelling(first + 1) == "<") {
                templated = true;
                first = close(first + 1, end, ">");
            } else if (t == "requires" && spelling(first + 1) == "(") {
                // Constrained declarations can precede the class/function name.
                // Skip balanced source text; do not evaluate the constraint.
                first = close(first + 1, end, ")");
            } else
                break;
        }
        if (first == end)
            return {};
        auto token = spelling(first);
        if (token == "module") {
            module.clear();
            for (auto i = first + 1; i < end; ++i)
                module += spelling(i);
            return hidden;
        }
        if (token == "extern" && first + 2 == end && spelling(first + 1).starts_with('"'))
            return {};
        if (token == "static_assert" || token == "return" || token == "import" || token == "if" ||
            token == "for" || token == "while" || token == "switch")
            return hidden;
        auto &start = tokens[begin];
        auto &last = tokens[end - 1];
        auto signature = source.substr(start.begin, last.end - start.begin);
        auto report = [&](size_t at, const string &kind, string name = {}) {
            if (at >= end)
                return;
            if (name.empty())
                name = string(spelling(at));
            if (unqualified(name) == index.query.leaf && !name.empty())
                emit(qual(at, first, name), kind, signature, tokens[at], start, last);
        };
        if (!stack.empty() && stack.back().enumeration) {
            report(first, "EnumConstant");
            return hidden;
        }
        if (token == "namespace") {
            string name;
            for (auto i = first + 1; i < end && tokens[i].id(); i += 2) {
                if (!name.empty())
                    name += "::";
                name += spelling(i);
                report(first + 1, "Namespace", name);
                if (spelling(i + 1) != "::")
                    break;
            }
            return {name};
        }
        if (token == "class" || token == "struct" || token == "union" || token == "enum") {
            size_t id = first + 1;
            if (token == "enum" && (spelling(id) == "class" || spelling(id) == "struct"))
                ++id;
            while (id < end && spelling(id) == "[[")
                id = close(id, end, "]]");
            while (id + 1 < end && tokens[id].id() && tokens[id + 1].id() &&
                   spelling(id + 1) != "final")
                ++id;
            if (id == end || !tokens[id].id()) {
                if (token == "enum")
                    return {"", false, false, true};
                return {};
            }
            auto last_id = id;
            while (last_id + 2 < end && spelling(last_id + 1) == "::" && tokens[last_id + 2].id())
                last_id += 2;
            auto kind = token == "enum" ? "Enum" : templated ? "ClassTemplate" : "CXXRecord";
            report(last_id, kind);
            string name;
            for (auto i = id; i <= last_id; ++i)
                name += spelling(i);
            return {name, false, true, token == "enum"};
        }
        if (token == "using" || token == "concept") {
            if (first + 2 < end && spelling(first + 2) == "=")
                report(first + 1, token == "using" ? "TypeAlias" : "Concept");
            return hidden;
        }
        if (token == "typedef") {
            if (last.id())
                report(end - 1, "Typedef");
            return hidden;
        }
        bool member = !stack.empty() && stack.back().record;
        size_t variable = end;
        for (auto i = first; i < end; ++i) {
            auto t = spelling(i);
            if (t == "=" || t == ":" || t == ",")
                break;
            if (t == "[[") {
                i = close(i, end, "]]") - 1;
                continue;
            }
            if (t == "<") {
                i = close(i, end, ">") - 1;
                continue;
            }
            if (t == "operator") {
                string op = "operator";
                for (size_t j = i + 1; j < end; ++j) {
                    if (spelling(j) == "(" && j > i + 1)
                        break;
                    if (tokens[j].id())
                        op += " ";
                    op += spelling(j);
                }
                report(i, "Operator", op);
                return hidden;
            }
            if (t == "(") {
                if (i == first || !tokens[i - 1].id())
                    return hidden;
                size_t id = i - 1;
                auto candidate = spelling(id);
                if (candidate == "decltype" || candidate == "alignas" || candidate == "explicit" ||
                    candidate == "requires" || candidate == "__declspec" ||
                    candidate == "__attribute__") {
                    i = close(i, end, ")") - 1;
                    continue;
                }
                if (id == first && (!member || candidate != unqualified(stack.back().name)))
                    return hidden;
                bool destructor = id > first && spelling(id - 1) == "~";
                if (destructor)
                    report(id - 1, "CXXDestructor", "~" + string(candidate));
                else if (member && candidate == unqualified(stack.back().name))
                    report(id, "CXXConstructor");
                else
                    report(id, templated ? "FunctionTemplate" : member ? "CXXMethod" : "Function");
                return hidden;
            }
            if (tokens[i].id())
                variable = i;
        }
        if (variable != end && variable != first)
            report(variable, member ? "Field" : "Var");
        return hidden;
    }

  public:
    Reader(Index &idx, const string &file_name, View input)
        : index(idx), file(file_name), source(input) {}
    void run() {
        lex();
        size_t first = 0;
        for (size_t i = 0; i < tokens.size(); ++i) {
            if (stack.size() > 192) {
                index.truncated = true;
                return;
            }
            auto t = spelling(i);
            if (!stack.empty() && stack.back().hidden) {
                if (t == "{")
                    stack.push_back({"", true});
                else if (t == "}") {
                    stack.pop_back();
                    first = i + 1;
                }
                continue;
            }
            if (t == "(" || t == "[" || t == "[[") {
                i = close(i, tokens.size(), t == "(" ? ")" : t == "[" ? "]" : "]]") - 1;
                continue;
            }
            if (t == "{") {
                stack.push_back(segment(first, i, true));
                first = i + 1;
            } else if (t == "}") {
                if (!stack.empty()) {
                    if (stack.back().enumeration)
                        segment(first, i, false);
                    stack.pop_back();
                }
                first = i + 1;
            } else if (t == ";" || (t == "," && !stack.empty() && stack.back().enumeration)) {
                segment(first, i, false);
                first = i + 1;
            } else if (t == ":" && i == first + 1 &&
                       (spelling(first) == "public" || spelling(first) == "private" ||
                        spelling(first) == "protected"))
                first = i + 1;
        }
    }
};
} // namespace

void declarations(Index &index, const string &file, const string &content) {
    Reader(index, file, content).run();
}
} // namespace cx::reference
