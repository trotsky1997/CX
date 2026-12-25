// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <charconv>
#include <array>
#include <cctype>

namespace cx::migration::cmake {
bool truth(const string &v) {
    auto t = upper(v);
    return !(t.empty() || t == "0" || t == "OFF" || t == "NO" || t == "FALSE" || t == "N" ||
             t == "IGNORE" || t == "NOTFOUND" || t.ends_with("-NOTFOUND"));
}
bool boolean(const string &v) {
    auto t = upper(v);
    if (t == "YES" || t == "ON" || t == "TRUE" || t == "Y")
        return true;
    double x = 0;
    auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), x);
    return ec == std::errc{} && p == v.data() + v.size() && x != 0;
}
string Project::expand(const Scope &sc, const string &s, const Location &at, int level) {
    if (level > 40)
        at.error("variable nesting limit", "limit");
    string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] != '$') {
            out += s[i++];
            continue;
        }
        size_t b = i + 1;
        bool from_cache = false;
        if (s.compare(b, 4, "ENV{") == 0)
            at.error("environment lookup is not reproducible. Use a cache variable and pass -D",
                     "environment");
        if (s.compare(b, 6, "CACHE{") == 0) {
            b += 5;
            from_cache = true;
        }
        if (b == s.size() || s[b] != '{') {
            out += s[i++];
            continue;
        }
        int balance = 1;
        size_t k = ++b;
        while (k < s.size() && balance) {
            if (s[k] == '{')
                ++balance;
            if (s[k] == '}')
                --balance;
            ++k;
        }
        if (balance)
            at.error("unterminated variable reference", "syntax");
        auto var = expand(sc, s.substr(b, k - b - 1), at, level + 1);
        auto value = from_cache ? (cache.contains(var) ? cache.at(var) : "") : sc.value(var);
        if (var == "CMAKE_CURRENT_LIST_LINE")
            value = std::to_string(at.line);
        if (out.size() + value.size() > 8 * 1024 * 1024)
            at.error("variable expansion exceeds limit", "limit");
        out += value;
        i = k;
        ctx.tick(at, 1 + value.size() / 64);
    }
    return out;
}
Strings Project::arguments(const Scope &sc, const Command &cmd, std::vector<bool> *quoted) {
    Strings args;
    for (auto &a : cmd.args) {
        auto s = a.form == Form::bracket ? a.text : expand(sc, a.text, a.at);
        std::replace(s.begin(), s.end(), '\x1d', '$');
        if (a.form == Form::raw)
            extend(args, list(s));
        else
            args.push_back(s);
        if (quoted)
            quoted->resize(args.size(), a.form != Form::raw);
        if (args.size() > 250000)
            cmd.at.error("expanded command exceeds argument limit", "limit");
    }
    ctx.tick(cmd.at, args.size());
    return args;
}
namespace {
using Version = std::array<int, 4>;
Version version(const string &s) {
    Version v{};
    size_t i = 0;
    for (auto &x : v) {
        if (i == s.size())
            break;
        auto [p, ec] = std::from_chars(s.data() + i, s.data() + s.size(), x);
        if (ec != std::errc{} || p == s.data() + s.size() || *p != '.')
            break;
        i = static_cast<size_t>(p - s.data()) + 1;
    }
    return v;
}
bool compare(const string &op, const string &a, const string &b, const Location &at) {
    string type = op;
    int order = 0;
    if (type.starts_with("VERSION_")) {
        auto x = version(a), y = version(b);
        type.erase(0, 8);
        order = x < y ? -1 : x == y ? 0 : 1;
    } else if (type.starts_with("STR")) {
        type.erase(0, 3);
        order = a.compare(b);
    } else {
        double x = 0, y = 0;
        if (std::from_chars(a.data(), a.data() + a.size(), x).ec != std::errc{} ||
            std::from_chars(b.data(), b.data() + b.size(), y).ec != std::errc{})
            return false;
        order = x < y ? -1 : x == y ? 0 : 1;
    }
    if (type == "EQUAL")
        return order == 0;
    if (type == "LESS")
        return order < 0;
    if (type == "GREATER")
        return order > 0;
    if (type == "LESS_EQUAL")
        return order <= 0;
    if (type == "GREATER_EQUAL")
        return order >= 0;
    at.error("unsupported comparison " + op);
}
struct Predicate {
    Project &p;
    Scope &scope;
    const Location &at;
    Strings args;
    std::vector<bool> quoted;
    size_t pos = 0;
    bool is(const string &t) const { return pos < args.size() && !quoted[pos] && args[pos] == t; }
    string take(bool defer = false) {
        if (pos >= args.size())
            at.error("incomplete condition", "syntax");
        auto index = pos++;
        auto &s = args[index];
        return defer && !quoted[index] ? scope.value(s, s) : s;
    }
    bool unary(int depth) {
        if (depth > 128)
            at.error("condition nesting limit", "limit");
        if (is("NOT")) {
            ++pos;
            return !unary(depth + 1);
        }
        if (is("(")) {
            ++pos;
            auto result = chain(depth + 1);
            if (!is(")"))
                at.error("unbalanced condition", "syntax");
            ++pos;
            return result;
        }
        if (is("DEFINED")) {
            ++pos;
            auto key = take();
            if (key.starts_with("ENV{"))
                at.error("environment conditions need a cache override", "environment");
            if (key.starts_with("CACHE{") && key.ends_with("}"))
                return p.cache.contains(key.substr(6, key.size() - 7));
            return scope.vars.contains(key);
        }
        if (is("TARGET")) {
            ++pos;
            auto name = take();
            const auto custom = p.custom.find(name);
            return p.models.contains(name) || p.aliases.contains(name) ||
                   (custom != p.custom.end() && !custom->second.target.empty());
        }
        if (is("TEST")) {
            ++pos;
            const auto name = take();
            const auto test = p.tests.find(name);
            return test != p.tests.end() && test->second.directory == scope.dir;
        }
        if (is("COMMAND")) {
            ++pos;
            auto k = lower(take());
            return p.functions.contains(k) || known(k);
        }
        if (is("POLICY")) {
            ++pos;
            string policy = take();
            return policy.size() == 7 && policy.starts_with("CMP") && policy <= "CMP0177";
        }
        if (is("IS_ABSOLUTE")) {
            ++pos;
            return path(take()).is_absolute();
        }
        if (is("EXISTS") || is("IS_DIRECTORY")) {
            auto op = take();
            auto name = take();
            if (name.empty())
                return false;
            auto f = scope.dir / path(name);
            auto rel = u8(f.lexically_normal().lexically_relative(p.ctx.root));
            if (p.ctx.generated.contains(rel))
                return op == "EXISTS";
            if (op == "EXISTS" && p.ctx.available(f, at))
                return true;
            return p.ctx.available(f, at, true);
        }
        size_t idx = pos;
        auto left = take(true);
        if (pos >= args.size() || is(")") || is("AND") || is("OR")) {
            if (!quoted[idx] && scope.vars.contains(args[idx]))
                return truth(left);
            return boolean(left);
        }
        auto op = take();
        if (op == "IN_LIST") {
            auto members = list(scope.value(take()));
            return std::find(members.begin(), members.end(), left) != members.end();
        }
        auto rhs = take(true);
        if (op == "MATCHES") {
            auto m = match(rhs, left, at, p.ctx);
            save_match(scope, m);
            return m.start != string::npos;
        }
        if (op == "PATH_EQUAL")
            return path(left) == path(rhs);
        static const std::set<string> relations = {"EQUAL",
                                                   "LESS",
                                                   "GREATER",
                                                   "LESS_EQUAL",
                                                   "GREATER_EQUAL",
                                                   "STREQUAL",
                                                   "STRLESS",
                                                   "STRGREATER",
                                                   "STRLESS_EQUAL",
                                                   "STRGREATER_EQUAL",
                                                   "VERSION_EQUAL",
                                                   "VERSION_LESS",
                                                   "VERSION_GREATER",
                                                   "VERSION_LESS_EQUAL",
                                                   "VERSION_GREATER_EQUAL"};
        if (!relations.contains(op))
            at.error("unsupported condition operator " + op, "condition");
        return compare(op, left, rhs, at);
    }
    bool chain(int depth) {
        auto value = unary(depth);
        while (is("AND") || is("OR")) {
            bool both = take() == "AND";
            bool v = unary(depth);
            value = both ? (value && v) : (value || v);
        }
        return value;
    }
};
Strings fields(const string &s, char sep, size_t max = string::npos) {
    Strings args;
    int nesting = 0;
    size_t b = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 1 < s.size() && s[i + 1] == '<') {
            ++nesting;
            ++i;
        } else if (s[i] == '>' && nesting)
            --nesting;
        else if (!nesting && s[i] == sep && args.size() + 1 < max) {
            args.push_back(s.substr(b, i - b));
            b = i + 1;
        }
    }
    args.push_back(s.substr(b));
    return args;
}
} // namespace
bool Project::condition(Scope &scope, const Command &cmd) {
    Predicate p{*this, scope, cmd.at, {}, {}};
    p.args = arguments(scope, cmd, &p.quoted);
    if (p.args.empty())
        return false;
    auto value = p.chain(0);
    if (p.pos != p.args.size())
        cmd.at.error("unexpected condition operand", "syntax");
    return value;
}
string Project::resolve(string id, const Location &at) const {
    std::set<string> seen;
    while (aliases.contains(id)) {
        if (!seen.insert(id).second)
            at.error("target alias cycle", "cycle");
        id = aliases.at(id);
    }
    return id;
}
string Project::expr(const string &s, const Location &at, const string &language,
                     const string &owner, int level) {
    if (level > 48)
        at.error("generator expression nesting limit", "limit");
    auto eval = [&](const string &arg) { return expr(arg, at, language, owner, level + 1); };
    auto yes = [](bool result) -> string { return result ? "1" : "0"; };
    auto group = [&](const string &body) -> string {
        ctx.tick(at);
        auto head = fields(body, ':', 2);
        auto op = eval(head.front());
        // Generation-phase files do not have a consuming target or language.
        // Explicit named target existence is context-free and may resolve
        // after the complete configure pass. Restrict other expressions to
        // the current bounded context-independent evaluator.
        if (language == "GENERATION") {
            static const std::set<string> allowed = {"0", "1", "CONFIG", "BOOL", "NOT", "IF",
                "AND", "OR", "STREQUAL", "EQUAL", "VERSION_LESS", "VERSION_GREATER",
                "VERSION_EQUAL", "VERSION_LESS_EQUAL", "VERSION_GREATER_EQUAL",
                "SEMICOLON", "COMMA", "ANGLE-R", "LOWER_CASE", "UPPER_CASE", "IN_LIST",
                "JOIN", "TARGET_EXISTS", "TARGET_NAME_IF_EXISTS", "TARGET_NAME", "PLATFORM_ID",
                "CXX_COMPILER_ID", "C_COMPILER_ID", "CXX_COMPILER_VERSION", "C_COMPILER_VERSION"};
            if (!allowed.contains(op))
                at.error("file(GENERATE) expression requires unsupported generation context: " + op, "generator");
        }
        auto tail = head.size() > 1 ? head[1] : string{};
        if (op == "0" || op == "INSTALL_INTERFACE")
            return "";
        if (op == "1" || op == "BUILD_INTERFACE" || op == "BUILD_LOCAL_INTERFACE" ||
            op == "LINK_ONLY" || op == "COMPILE_ONLY")
            return eval(tail);
        if (op == "CONFIG" && head.size() == 1)
            return profile;
        if (op == "SEMICOLON")
            return ";";
        if (op == "COMMA")
            return ",";
        if (op == "ANGLE-R")
            return ">";
        if (op == "QUOTE")
            return "\"";
        if (op == "BOOL")
            return yes(truth(eval(tail)));
        if (op == "NOT")
            return yes(!truth(eval(tail)));
        if (op == "LOWER_CASE")
            return lower(eval(tail));
        if (op == "UPPER_CASE")
            return upper(eval(tail));
        if (op == "TARGET_EXISTS" || op == "TARGET_NAME_IF_EXISTS" || op == "TARGET_NAME" ||
            op == "TARGET_FILE") {
            auto name = eval(tail);
            bool found = models.contains(resolve(name, at));
            if (op == "TARGET_EXISTS")
                return yes(found);
            if (!found && op != "TARGET_NAME_IF_EXISTS")
                at.error("unknown target " + name, "dependency");
            if (op == "TARGET_FILE" && language != "TEST")
                at.error("target file reference is supported only in a test command");
            return found ? name : "";
        }
        auto vars = fields(tail, ',');
        auto value = [&](size_t n) {
            if (n >= vars.size())
                at.error("missing operand of $<" + op + ">", "syntax");
            return eval(vars[n]);
        };
        if (op == "IF") {
            if (vars.size() != 3)
                at.error("$<IF> requires three arguments", "syntax");
            return truth(value(0)) ? value(1) : value(2);
        }
        if (op == "AND" || op == "OR") {
            for (size_t i = 0; i < vars.size(); ++i)
                if (truth(value(i)) == (op == "OR"))
                    return yes(op == "OR");
            return yes(op == "AND");
        }
        if (op == "STREQUAL" || op == "EQUAL" || op.starts_with("VERSION_"))
            return yes(compare(op, value(0), value(1), at));
        if (op == "IN_LIST" || op == "JOIN") {
            auto a = value(0), b = value(1);
            if (op == "JOIN")
                return join(list(a), b);
            auto items = list(b);
            return yes(std::find(items.begin(), items.end(), a) != items.end());
        }
        if (op == "TARGET_PROPERTY") {
            string key = value(vars.size() - 1);
            auto id = resolve(vars.size() > 1 ? value(0) : owner, at);
            if (!models.contains(id))
                at.error("unknown target in property expression", "dependency");
            auto &t = models.at(id);
            if (t.settings.contains(key))
                return t.settings.at(key);
            string base = key.starts_with("INTERFACE_") ? key.substr(10) : key;
            auto &pieces = (key == base ? t.own : t.exposed).get(base);
            Strings all;
            for (auto &piece : pieces)
                all.push_back(eval(piece.value));
            return join(all, ";");
        }
        string expected;
        if (op == "CONFIG")
            expected = profile;
        else if (op == "PLATFORM_ID")
            expected = top.value("CMAKE_SYSTEM_NAME");
        else if (op == "CXX_COMPILER_ID" || op == "C_COMPILER_ID")
            expected = top.value("CMAKE_" + op);
        else if (op == "CXX_COMPILER_VERSION" || op == "C_COMPILER_VERSION")
            return top.value("CMAKE_" + op);
        else if (op == "COMPILE_LANGUAGE" || op == "LINK_LANGUAGE")
            expected = language;
        else if (op == "COMPILE_LANG_AND_ID" || op == "LINK_LANG_AND_ID") {
            if (value(0) != language)
                return "0";
            vars.erase(vars.begin());
            expected = top.value("CMAKE_" + language + "_COMPILER_ID");
        } else
            at.error("generator expression $<" + op + "> cannot be represented", "generator");
        if (head.size() == 1)
            return expected;
        for (auto &candidate : vars)
            if ((op == "CONFIG" ? upper(eval(candidate)) == upper(expected)
                                : eval(candidate) == expected))
                return "1";
        return "0";
    };
    string out;
    for (size_t pos = 0; pos < s.size();) {
        auto start = s.find("$<", pos);
        if (start == string::npos) {
            out.append(s, pos);
            break;
        }
        out.append(s, pos, start - pos);
        size_t end = start + 2;
        int nesting = 1;
        while (end < s.size() && nesting) {
            if (s[end] == '$' && end + 1 < s.size() && s[end + 1] == '<') {
                ++nesting;
                ++end;
            } else if (s[end] == '>')
                --nesting;
            ++end;
        }
        if (nesting)
            at.error("unclosed generator expression", "syntax");
        out += group(s.substr(start + 2, end - start - 3));
        pos = end;
        if (out.size() > 8 * 1024 * 1024)
            at.error("generator expansion exceeds limit", "limit");
    }
    return out;
}
} // namespace cx::migration::cmake
