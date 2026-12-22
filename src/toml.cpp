#include "manifest.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace cx {
namespace {
[[noreturn]] void parse_issue(const string &file, const toml::source_position &pos,
                              const string &message) {
    throw ManifestProblem(message, {{"file", file}, {"line", pos.line}, {"column", pos.column}});
}
Json to_json(const toml::node &n, const string &origin, unsigned depth = 0) {
    if (depth > 96)
        parse_issue(origin, n.source().begin, "nested too deeply");
    if (auto table = n.as_table()) {
        Json obj = Json::object();
        for (auto &&[key, value] : *table) {
            auto name = string(key.str());
            if (name.contains('\0'))
                parse_issue(origin, key.source().begin, "NUL in key");
            obj[name] = to_json(value, origin, depth + 1);
        }
        return obj;
    }
    if (auto array = n.as_array()) {
        Json out = Json::array();
        for (auto &&value : *array)
            out.push_back(to_json(value, origin, depth + 1));
        return out;
    }
    if (auto s = n.as_string()) {
        if (s->get().contains('\0'))
            parse_issue(origin, n.source().begin, "embedded NUL in string");
        return s->get();
    }
    if (auto number = n.as_integer())
        return number->get();
    if (auto number = n.as_floating_point()) {
        if (!std::isfinite(number->get()))
            parse_issue(origin, n.source().begin, "configuration values must be finite");
        return number->get();
    }
    if (auto flag = n.as_boolean())
        return flag->get();
    parse_issue(origin, n.source().begin, "use a quoted ISO string for a date or time");
}
string literal(const Json &value, unsigned level = 0) {
    if (value.is_null() || value.is_discarded())
        fail("toml", "TOML cannot encode null");
    if (value.is_object()) {
        Strings items;
        for (const auto &[key, item] : value.items())
            items.push_back(toml_key(key) + " = " + literal(item, level + 1));
        return items.empty() ? "{}" : "{ " + join(items, ", ") + " }";
    }
    if (value.is_array()) {
        Strings items;
        for (auto &item : value)
            items.push_back(literal(item, level + 1));
        auto body = join(items, ", ");
        if (!level && body.size() > 90 && items.size() > 1)
            return "[\n    " + join(items, ",\n    ") + ",\n]";
        return "[" + body + "]";
    }
    auto result = value.dump();
    if (value.is_string()) {
        string escaped;
        for (auto c : result)
            if (c == 127)
                escaped += "\\u007F";
            else
                escaped += c;
        return escaped;
    }
    return result;
}
void emit_table(string &text, const Json &data, const string &prefix) {
    bool leaf = data.empty() || std::any_of(data.begin(), data.end(),
                                            [](const Json &field) { return !field.is_object(); });
    if (!prefix.empty() && leaf) {
        if (!text.empty())
            text += '\n';
        text += "[" + prefix + "]\n";
    }
    for (auto &[name, item] : data.items())
        if (!item.is_object())
            text += toml_key(name) + " = " + literal(item) + "\n";
    auto descend = [&](const string &name, const Json &item) {
        string section = prefix.empty() ? toml_key(name) : prefix + "." + toml_key(name);
        emit_table(text, item, section);
    };
    if (prefix.empty())
        for (auto first : {"workspace", "package"})
            if (data.contains(first) && data.at(first).is_object())
                descend(first, data.at(first));
    for (auto &[name, item] : data.items())
        if (item.is_object() && (!prefix.empty() || (name != "workspace" && name != "package")))
            descend(name, item);
}
} // namespace
Json parse_toml(const string &text, const string &origin) {
    if (text.size() > 32 * 1024 * 1024)
        fail("toml", origin + ": manifest exceeds 32 MiB");
    try {
        return to_json(toml::parse(text, origin), origin);
    } catch (const toml::parse_error &e) {
        parse_issue(origin, e.source().begin, string(e.description()));
    }
}
Json manifest_location(const Path &file, const string &field, bool key_position) {
    // Walk the parsed syntax tree so dots inside quoted keys and [index]
    // suffixes cannot be confused with literal characters in a key.
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 32 * 1024 * 1024)
        return nullptr;
    auto table = toml::parse(read(file), u8(file));
    Json best;
    auto consider = [&](const toml::source_position &pos, const string &path) {
        best = {{"file", u8(file)}, {"line", pos.line}, {"column", pos.column}, {"field", path}};
    };
    auto visit = [&](auto &&self, const toml::node &node, const string &path,
                     unsigned depth) -> void {
        if (depth > 96 || path == field)
            return;
        if (auto entries = node.as_table()) {
            for (auto &&[k, value] : *entries) {
                auto next = path.empty() ? "" : path + ".";
                next += toml_key(string(k.str()));
                if (next != field && !field.starts_with(next + ".") &&
                    !field.starts_with(next + "["))
                    continue;
                consider(key_position || next != field ? k.source().begin : value.source().begin,
                         next);
                self(self, value, next, depth + 1);
                break;
            }
        } else if (auto items = node.as_array()) {
            for (size_t i = 0; i < items->size(); ++i) {
                auto next = path + "[" + std::to_string(i) + "]";
                if (next != field && !field.starts_with(next + ".") &&
                    !field.starts_with(next + "["))
                    continue;
                auto &value = items->at(i);
                consider(value.source().begin, next);
                self(self, value, next, depth + 1);
                break;
            }
        }
    };
    visit(visit, table, "", 0);
    return best;
}
Json toml_locations(const Path &file, const Path &root) {
    Json fields = Json::object();
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 32 * 1024 * 1024)
        fail("toml", "invalid manifest " + u8(file));
    auto relative = u8(file.lexically_relative(root));
    auto visit = [&](auto &&self, const toml::node &node, const string &key,
                     unsigned depth) -> void {
        if (depth > 96)
            fail("toml", "nesting limit exceeded in " + relative);
        if (auto table = node.as_table(); table && !table->empty()) {
            for (auto &&[child, value] : *table) {
                auto path = key.empty() ? "" : key + ".";
                self(self, value, path + toml_key(string(child.str())), depth + 1);
            }
            return;
        }
        auto pos = node.source().begin;
        fields[key] = {{"file", relative},
                       {"field", key},
                       {"line", pos.line},
                       {"column", pos.column},
                       {"value", to_json(node, relative, depth)}};
    };
    try {
        auto doc = toml::parse(read(file), relative);
        visit(visit, doc, "", 0);
    } catch (const toml::parse_error &e) {
        fail("toml", string(e.description()));
    }
    return fields;
}
string toml_key(const string &name) {
    if (!name.empty() &&
        name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == string::npos)
        return name;
    return literal(Json(name));
}
string emit_toml(const Json &document) {
    if (!document.is_object())
        fail("toml", "expected a table");
    string text;
    emit_table(text, document, "");
    if (parse_toml(text, "generated cx.toml") != document)
        fail("toml", "manifest serialization would lose information");
    return text;
}
string format_toml(const string &text, const string &origin) {
    auto parsed = parse_toml(text, origin);
    // Keep arrays, comments, table order, user quoting and integer grouping.
    // Never run a destructive round trip through an unordered DOM.
    std::istringstream lines(text);
    string output, line;
    bool blank = false;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        auto content = trim(line);
        if (content.empty()) {
            blank = true;
            continue;
        }
        if (blank && !output.empty())
            output += '\n';
        blank = false;
        char quote = 0;
        size_t equal = string::npos;
        if (!content.starts_with('[') && !content.starts_with('{'))
            for (size_t i = 0; i < content.size(); ++i) {
                char c = content[i];
                if (quote) {
                    if (quote == '"' && c == '\\')
                        ++i;
                    else if (c == quote)
                        quote = 0;
                    continue;
                }
                if (c == '"' || c == '\'')
                    quote = c;
                else if (c == '#' || c == '[' || c == '{')
                    break;
                else if (c == '=') {
                    equal = i;
                    break;
                }
            }
        if (equal != string::npos)
            output +=
                trim(content.substr(0, equal)) + " = " + trim(content.substr(equal + 1)) + "\n";
        else {
            line.erase(line.find_last_not_of(" \t\r") + 1);
            output += line + "\n";
        }
    }
    try {
        if (parse_toml(output, origin) == parsed)
            return output;
    } catch (const internal::Failure &) {
    }
    // Multiline literals may be whitespace-sensitive.
    return text;
}
string edit_toml(const string &text, const string &section, const string &key, const Json &value) {
    // Dependency edits touch the selected table only. Positions are reported
    // as Unicode code points by toml++, while std::string indexes bytes.
    Json expected = parse_toml(text, "cx.toml");
    auto syntax = toml::parse(text);
    auto offset = [&](const auto &pos) {
        size_t start = 0;
        for (size_t line = 1; line < pos.line; ++line) {
            auto next = text.find('\n', start);
            if (next == string::npos)
                fail("toml", "invalid line position");
            start = next + 1;
        }
        if (!start && text.starts_with("\xEF\xBB\xBF"))
            start = 3;
        for (size_t i = 1; i < pos.column && start < text.size(); ++i) {
            ++start;
            while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80)
                ++start;
        }
        return start;
    };
    string out = text;
    string nl = text.contains("\r\n") ? "\r\n" : "\n";
    string line = value.is_null() ? "" : toml_key(key) + " = " + literal(value) + nl;
    auto table = syntax[section].as_table();
    if (!table) {
        if (value.is_null() || expected.contains(section))
            fail("dependency", "invalid or missing [" + section + "]");
        if (!out.ends_with('\n'))
            out += nl;
        out += nl + "[" + section + "]" + nl + line;
        expected[section] = Json::object();
    }
    if (value.is_null()) {
        if (!expected.at(section).contains(key))
            fail("dependency", key + " is not a member of " + section);
        expected[section].erase(key);
    } else {
        if (expected.at(section).contains(key))
            fail("dependency", "dependency already declared: " + key);
        expected[section][key] = value;
    }
    auto child = table ? table->get(key) : nullptr;
    if (table && !table->is_inline() && value.is_object()) {
        // Nested [registries.team] and [dependencies.math] tables need no
        // explicit parent. Never insert into an implicit parent's first child.
        bool nested = false;
        for (auto &[_, item] : *table)
            if (auto sub = item.as_table(); sub && !sub->is_inline())
                nested = true;
        if (nested) {
            if (!out.ends_with('\n'))
                out += nl;
            out += nl + "[" + toml_key(section) + "." + toml_key(key) + "]" + nl;
            for (auto &[field, v] : value.items())
                out += toml_key(field) + " = " + literal(v) + nl;
            if (parse_toml(out, "edited cx.toml") != expected)
                fail("toml", "unsafe nested dependency edit");
            return out;
        }
    }
    if (table && !table->is_inline() && value.is_null() && child && child->is_table() &&
        !child->as_table()->is_inline()) {
        std::map<size_t, size_t, std::greater<size_t>> ranges;
        auto span = [&](size_t from, size_t to) {
            auto first = from ? text.rfind('\n', from - 1) : string::npos;
            first = first == string::npos ? (text.starts_with("\xEF\xBB\xBF") ? 3 : 0) : first + 1;
            auto last = text.find('\n', to);
            auto comment = text.find('#', to);
            ranges[first] = (comment != string::npos && comment < last)
                                ? comment
                                : (last == string::npos ? text.size() : last + 1);
        };
        auto pos = offset(child->source().begin);
        if (text.at(pos) == '[')
            span(pos, pos);
        for (auto &[_, node] : *child->as_table())
            span(offset(node.source().begin), offset(node.source().end));
        for (auto [from, to] : ranges)
            out.erase(from, to - from);
        if (expected.at(section).empty() && !parse_toml(out, "cx.toml").contains(section))
            expected.erase(section);
    } else if (table && table->is_inline()) {
        auto start = offset(table->source().begin), end = offset(table->source().end);
        out.replace(start, end - start, literal(expected.at(section)));
    } else if (table && value.is_null()) {
        auto entry = table->get(key);
        auto start = offset(entry->source().begin);
        auto first = start ? out.rfind('\n', start - 1) : string::npos;
        first = first == string::npos ? (text.starts_with("\xEF\xBB\xBF") ? 3 : 0) : first + 1;
        auto end = offset(entry->source().end);
        auto next = out.find('\n', end);
        auto comment = out.find('#', end);
        if (comment != string::npos && comment < next)
            out.erase(first, comment - first);
        else
            out.erase(first, (next == string::npos ? out.size() : next + 1) - first);
        // Only a real explicit table survives removal of the final dotted key.
        // A table name in a comment or string must not change this decision.
        if (expected.at(section).empty() && !parse_toml(out, "cx.toml").contains(section))
            expected.erase(section);
    } else if (table) {
        auto pos = offset(table->source().begin);
        // Explicit table or an implicit table introduced by a dotted key.
        if (out.at(pos) == '[') {
            auto next = out.find('\n', pos);
            if (next == string::npos)
                out += nl + line;
            else
                out.insert(next + 1, line);
        } else {
            auto start = pos ? out.rfind('\n', pos - 1) : string::npos;
            size_t first =
                start == string::npos ? (text.starts_with("\xEF\xBB\xBF") ? 3 : 0) : start + 1;
            out.insert(first, toml_key(section) + "." + line);
        }
    }
    if (parse_toml(out, "edited cx.toml") != expected)
        fail("toml", "refusing an edit that would change unrelated fields. Use a separate [" +
                         section + "] table.");
    return out;
}
} // namespace cx
