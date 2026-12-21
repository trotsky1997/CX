// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <charconv>
#include <cstdint>
#include <limits>

namespace cx::migration::cmake {
namespace {
using Number = std::int64_t;
struct Math {
    const string &s;
    const Location &at;
    size_t pos = 0;
    void skip() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
            ++pos;
    }
    [[noreturn]] void bad() const {
        at.error("invalid or overflowing math(EXPR) expression", "math");
    }
    Number parse(int min = 0, int depth = 0) {
        if (depth > 64)
            at.error("expression nesting limit", "limit");
        skip();
        if (pos == s.size())
            bad();
        Number left = 0;
        if (s[pos] == '(') {
            ++pos;
            left = parse(0, depth + 1);
            skip();
            if (pos == s.size() || s[pos++] != ')')
                bad();
        } else if (s[pos] == '~' || s[pos] == '-' || s[pos] == '+') {
            char c = s[pos++];
            left = parse(7, depth + 1);
            if (c == '~')
                left = ~left;
            if (c == '-') {
                if (left == std::numeric_limits<Number>::min())
                    bad();
                left = -left;
            }
        } else {
            bool hex = s.compare(pos, 2, "0x") == 0 || s.compare(pos, 2, "0X") == 0;
            if (hex)
                pos += 2;
            const auto [p, ec] =
                std::from_chars(s.data() + pos, s.data() + s.size(), left, hex ? 16 : 10);
            if (ec != std::errc{})
                bad();
            pos = static_cast<size_t>(p - s.data());
        }
        static const std::map<char, int> ops = {{'|', 1}, {'^', 2}, {'&', 3}, {'<', 4}, {'>', 4},
                                                {'+', 5}, {'-', 5}, {'*', 6}, {'/', 6}, {'%', 6}};
        constexpr auto low = std::numeric_limits<Number>::min(),
                       high = std::numeric_limits<Number>::max();
        while (true) {
            skip();
            if (pos == s.size() || s[pos] == ')')
                break;
            auto op = s[pos];
            if (!ops.contains(op))
                bad();
            int precedence = ops.at(op);
            if (precedence < min)
                break;
            ++pos;
            if ((op == '<' || op == '>') && (pos == s.size() || s[pos++] != op))
                bad();
            Number rhs = parse(precedence + 1, depth + 1);
            switch (op) {
            case '+':
                if ((rhs > 0 && left > high - rhs) || (rhs < 0 && left < low - rhs))
                    bad();
                left += rhs;
                break;
            case '-':
                if ((rhs < 0 && left > high + rhs) || (rhs > 0 && left < low + rhs))
                    bad();
                left -= rhs;
                break;
            case '*':
                if (left > 0   ? (rhs > high / left || rhs < low / left)
                    : left < 0 ? (rhs > 0 ? left < low / rhs : rhs < high / left)
                               : false)
                    bad();
                left *= rhs;
                break;
            case '/':
            case '%':
                if (rhs == 0 || (left == low && rhs == -1))
                    bad();
                left = op == '/' ? left / rhs : left % rhs;
                break;
            case '&':
                left &= rhs;
                break;
            case '|':
                left |= rhs;
                break;
            case '^':
                left ^= rhs;
                break;
            case '<':
            case '>':
                if (rhs < 0 || rhs > 63)
                    bad();
                left = op == '<' ? left << rhs : left >> rhs;
                break;
            default:
                bad();
            }
        }
        return left;
    }
};
void parse_arguments(Scope &sc, Strings a, const Location &at) {
    size_t start = 0;
    if (!a.empty() && a.front() == "PARSE_ARGV") {
        expect(a, 6, at, "cmake_parse_arguments(PARSE_ARGV)");
        int b = number(a[1], at, 0, 250000), end = number(sc.value("ARGC", "0"), at, 0, 250000);
        start = 2;
        for (int i = b; i < end; ++i)
            a.push_back(sc.value("ARGV" + std::to_string(i)));
    }
    expect(a, start + 4, at, "cmake_parse_arguments");
    auto prefix = a[start] + "_";
    std::map<string, int> roles;
    for (int i = 0; i < 3; ++i)
        for (auto &name : list(a[start + 1 + i])) {
            if (!roles.emplace(name, i).second)
                at.error("duplicate keyword " + name, "syntax");
            if (!i)
                sc.put(prefix + name, "FALSE");
            else
                sc.vars.erase(prefix + name);
        }
    Variables values;
    Strings missing;
    string name;
    for (size_t i = start + 4; i < a.size(); ++i) {
        auto &value = a[i];
        if (roles.contains(value)) {
            if (!name.empty() && !values.contains(name))
                unique_add(missing, name);
            name = value;
            int role = roles.at(name);
            if (role == 0) {
                sc.put(prefix + name, "TRUE");
                name.clear();
            } else if (role == 1)
                values.erase(name);
            continue;
        }
        auto key = name.empty() ? "UNPARSED_ARGUMENTS" : name;
        if (values.contains(key))
            values[key] += ';';
        values[key] += value;
        if (!name.empty() && roles.at(name) == 1)
            name.clear();
    }
    if (!name.empty() && !values.contains(name))
        unique_add(missing, name);
    sc.vars.erase(prefix + "UNPARSED_ARGUMENTS");
    sc.vars.erase(prefix + "KEYWORDS_MISSING_VALUES");
    if (!missing.empty())
        sc.put(prefix + "KEYWORDS_MISSING_VALUES", join(missing, ";"));
    for (auto &[k, v] : values)
        sc.put(prefix + k, v);
}
} // namespace
bool Project::variables(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    auto need = [&](size_t n) { expect(a, n, at, cmd); };
    if (cmd == "set" || cmd == "unset") {
        need(1);
        auto name = a[0];
        if (name.starts_with("ENV{"))
            at.error("environment mutation requires a manual rule", "environment");
        auto to = &sc;
        size_t end = a.size();
        if (end > 1 && a.back() == "PARENT_SCOPE") {
            if (!sc.parent)
                at.error("PARENT_SCOPE without parent", "scope");
            to = sc.parent;
            --end;
        }
        auto where = std::find(a.begin() + 1, a.begin() + end, "CACHE");
        bool cached = where != a.begin() + end;
        if (cached) {
            end = static_cast<size_t>(where - a.begin());
            if (cmd == "set" && end + 2 >= a.size())
                at.error("cache entry lacks type or comment", "syntax");
        }
        if (cmd == "unset" || (!cached && end == 1)) {
            if (cached)
                cache.erase(name);
            if (cache.contains(name))
                to->put(name, cache.at(name));
            else
                to->vars.erase(name);
        } else {
            string value = join(slice(a, 1, end), ";");
            if (cached) {
                if (!cache.contains(name) || a.back() == "FORCE")
                    cache[name] = value;
                value = cache.at(name);
            }
            to->put(name, value);
        }
    } else if (cmd == "option" || cmd == "cmake_dependent_option") {
        need(cmd == "option" ? 2 : 5);
        if (cmd == "option" && a.size() > 3)
            at.error("ambiguous option", "syntax");
        auto val = a.size() < 3 ? "OFF" : a[2];
        if (cmd != "option") {
            for (auto &condition_text : list(a[3])) {
                Command cond{"if", at, {}};
                for (auto &item : words(condition_text, at))
                    cond.args.push_back({item, Form::raw, at});
                if (!condition(sc, cond)) {
                    sc.put(a[0], a[4]);
                    return true;
                }
            }
        }
        if (ctx.consumer && !sc.vars.contains(a[0]) && !cache.contains(a[0])) {
            auto prefix = upper(sc.value("PROJECT_NAME")) + "_";
            auto key = upper(a[0]);
            // Apply a static, tests-off subproject policy only to switches
            // owned by this project and its declared direct dependencies.
            if (key == prefix + "INSTALL" || key == prefix + "BUILD_TESTS" ||
                key == prefix + "BUILD_EXAMPLES" || key == prefix + "BUILD_TESTING" ||
                key == prefix + "BUILD_SHARED")
                ctx.selections[a[0]] = "OFF";
            for (auto &[_, spec] : ctx.imports.items()) {
                auto dep = upper(spec.at("package").get<string>());
                if (key == prefix + dep + "_EXTERNAL" || key == prefix + "USE_EXTERNAL_" + dep)
                    ctx.selections[a[0]] = "ON";
            }
            if (ctx.selections.contains(a[0]))
                sc.put(a[0], ctx.selections.at(a[0]));
        }
        if (!sc.vars.contains(a[0]))
            sc.put(a[0], cache.contains(a[0]) ? cache.at(a[0]) : (truth(val) ? "ON" : "OFF"));
        cache.try_emplace(a[0], sc.value(a[0]));
    } else if (cmd == "cmake_parse_arguments")
        parse_arguments(sc, a, at);
    else if (cmd == "math") {
        need(3);
        if (a[0] != "EXPR" || a.size() != 3)
            at.error("only decimal math(EXPR result expression) output is supported");
        Math calc{a[2], at};
        auto n = calc.parse();
        if (calc.pos != a[2].size())
            calc.bad();
        sc.put(a[1], std::to_string(n));
    } else if (cmd == "list") {
        need(2);
        auto &op = a[0], &key = a[1];
        auto v = list(sc.value(key));
        auto index = [&](const string &s, bool insert = false) {
            int size = static_cast<int>(v.size());
            int i = number(s, at, -size, size - (insert ? 0 : 1));
            return i < 0 ? i + size : i;
        };
        if (op == "APPEND" || op == "PREPEND")
            v.insert(op == "APPEND" ? v.end() : v.begin(), a.begin() + 2, a.end());
        else if (op == "LENGTH") {
            need(3);
            sc.put(a[2], std::to_string(v.size()));
            return true;
        } else if (op == "GET") {
            need(4);
            Strings out;
            for (size_t i = 2; i + 1 < a.size(); ++i)
                out.push_back(v.at(index(a[i])));
            sc.put(a.back(), join(out, ";"));
            return true;
        } else if (op == "JOIN") {
            need(4);
            sc.put(a[3], join(v, a[2]));
            return true;
        } else if (op == "FIND") {
            need(4);
            auto it = std::find(v.begin(), v.end(), a[2]);
            sc.put(a[3], it == v.end() ? "-1" : std::to_string(it - v.begin()));
            return true;
        } else if (op == "INSERT") {
            need(4);
            v.insert(v.begin() + index(a[2], true), a.begin() + 3, a.end());
        } else if (op == "REMOVE_AT") {
            std::set<int, std::greater<>> indices;
            for (auto &s : slice(a, 2))
                indices.insert(index(s));
            for (int i : indices)
                v.erase(v.begin() + i);
        } else if (op == "REMOVE_ITEM") {
            std::set<string> items(a.begin() + 2, a.end());
            std::erase_if(v, [&](auto &s) { return items.contains(s); });
        } else if (op == "REMOVE_DUPLICATES") {
            std::set<string> found;
            std::erase_if(v, [&](auto &s) { return !found.insert(s).second; });
        } else if (op == "SORT") {
            if (a.size() != 2)
                at.error("list(SORT) requires default ordering");
            std::sort(v.begin(), v.end());
        } else if (op == "REVERSE")
            std::reverse(v.begin(), v.end());
        else if (op == "POP_FRONT" || op == "POP_BACK") {
            for (size_t i = 2; i < std::max<size_t>(a.size(), 3); ++i) {
                if (v.empty()) {
                    if (i < a.size())
                        sc.vars.erase(a[i]);
                    continue;
                }
                auto it = op == "POP_FRONT" ? v.begin() : v.end() - 1;
                if (i < a.size())
                    sc.put(a[i], *it);
                v.erase(it);
            }
        } else if (op == "FILTER") {
            need(5);
            if ((a[2] != "INCLUDE" && a[2] != "EXCLUDE") || a[3] != "REGEX")
                at.error("invalid list(FILTER)", "syntax");
            std::erase_if(v, [&](auto &s) {
                return (match(a[4], s, at, ctx).start != string::npos) == (a[2] == "EXCLUDE");
            });
        } else if (op == "TRANSFORM") {
            need(4);
            if (a.size() != 4 || (a[2] != "APPEND" && a[2] != "PREPEND"))
                at.error("unsupported list(TRANSFORM) action");
            for (auto &s : v) {
                ctx.tick(at, 1 + (s.size() + a[3].size()) / 64);
                s = a[2] == "APPEND" ? s + a[3] : a[3] + s;
            }
        } else
            at.error("unsupported list operation " + op);
        sc.put(key, join(v, ";"));
    } else if (cmd == "string") {
        need(2);
        auto &op = a[0];
        if (op == "APPEND" || op == "PREPEND" || op == "CONCAT") {
            string value = join(slice(a, 2), "");
            auto previous = sc.value(a[1]);
            sc.put(a[1], op == "APPEND"    ? previous + value
                         : op == "PREPEND" ? value + previous
                                           : value);
        } else if (op == "TOLOWER" || op == "TOUPPER" || op == "STRIP" || op == "LENGTH") {
            need(3);
            auto &v = a[1];
            sc.put(a[2], op == "TOLOWER"   ? lower(v)
                         : op == "TOUPPER" ? upper(v)
                         : op == "STRIP"   ? trim(v)
                                           : std::to_string(v.size()));
        } else if (op == "JOIN") {
            need(3);
            sc.put(a[2], join(slice(a, 3), a[1]));
        } else if (op == "REPLACE") {
            need(5);
            auto s = join(slice(a, 4), "");
            replace_all(s, a[1], a[2]);
            sc.put(a[3], s);
        } else if (op == "SUBSTRING") {
            need(5);
            int b = number(a[2], at, 0, int(a[1].size())), n = number(a[3], at, -1, 1 << 28);
            sc.put(a[4], a[1].substr(b, n < 0 ? string::npos : size_t(n)));
        } else if (op == "FIND") {
            need(4);
            auto off = a.size() == 5 && a.back() == "REVERSE" ? a[1].rfind(a[2]) : a[1].find(a[2]);
            sc.put(a[3], off == string::npos ? "-1" : std::to_string(off));
        } else if (op == "REGEX") {
            need(5);
            bool replace = a[1] == "REPLACE";
            if (!replace && a[1] != "MATCH" && a[1] != "MATCHALL")
                at.error("unsupported string(REGEX) operation");
            if (replace)
                need(6);
            auto key = a[replace ? 4 : 3], rest = join(slice(a, replace ? 5 : 4), "");
            string output;
            while (true) {
                auto found = match(a[2], rest, at, ctx);
                if (found.start == string::npos) {
                    if (replace)
                        output += rest;
                    if (output.empty())
                        save_match(sc, found);
                    break;
                }
                save_match(sc, found);
                if (!replace) {
                    if (!output.empty())
                        output += ';';
                    output += found.groups[0];
                    if (a[1] == "MATCH")
                        break;
                } else {
                    output.append(rest, 0, found.start);
                    for (size_t i = 0; i < a[3].size(); ++i) {
                        if (a[3][i] == '\\' && i + 1 < a[3].size() && a[3][i + 1] >= '0' &&
                            a[3][i + 1] <= '9') {
                            size_t group = a[3][++i] - '0';
                            if (group < found.groups.size())
                                output += found.groups[group];
                        } else
                            output += a[3][i];
                        if (output.size() > 8 * 1024 * 1024)
                            at.error("regex expansion too large", "limit");
                    }
                }
                if (!found.size)
                    at.error("empty global regex match", "regex");
                rest.erase(0, found.start + found.size);
                ctx.tick(at, 1 + rest.size() / 128);
            }
            sc.put(key, output);
        } else
            at.error("unsupported string operation " + op);
    } else
        return false;
    return true;
}
} // namespace cx::migration::cmake
