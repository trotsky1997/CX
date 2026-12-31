#include "manifest_toml_detail.hpp"
#include "manifest_edit_syntax.hpp"
#include "project_model_work.hpp"
#include "cxfmt.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace cx {
namespace {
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
Json manifest_location(const Path &file, const string &field, bool key_position) {
    ProjectModelScope scope;
    // Walk the parsed syntax tree so dots inside quoted keys and [index]
    // suffixes cannot be confused with literal characters in a key.
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 32 * 1024 * 1024)
        return nullptr;
    auto table = toml::parse(read_manifest_text(file), u8(file));
    Json best;
    auto consider = [&](const toml::source_position &pos, const string &path) {
        best = {{"file", u8(file)}, {"line", pos.line}, {"column", pos.column}, {"field", path}};
    };
    auto visit = [&](auto &&self, const toml::node &node, const string &path,
                     unsigned depth) -> void {
        project_model_count(&ProjectModelWork::manifestNodes,1,project_manifest_nodes,"manifest TOML node budget exceeded (262144)");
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
    ProjectModelScope scope;
    Json fields = Json::object();
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 32 * 1024 * 1024)
        fail("toml", "invalid manifest " + u8(file));
    auto relative = u8(file.lexically_relative(root));
    auto visit = [&](auto &&self, const toml::node &node, const string &key,
                     unsigned depth) -> void {
        project_model_count(&ProjectModelWork::manifestNodes,1,project_manifest_nodes,"manifest TOML node budget exceeded (262144)");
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
                       {"value", toml_detail::to_json(node, relative, depth)}};
    };
    try {
        auto doc = toml::parse(read_manifest_text(file), relative);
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
    const auto result = fmt::format(text, fmt::Language::toml);
    if (!result.ok) {
        const auto &error = result.diagnostics.front();
        fail("toml", origin + ":" + std::to_string(error.position.line) + ":" +
            std::to_string(error.position.column) + ": " + error.message);
    }
    return result.text;
}
string edit_toml(const string &text, const string &section, const string &key, const Json &value) {
    using toml_native::TableOrigin;
    Json expected = parse_toml(text, "cx.toml");
    manifest_edit::Site site;
    toml_native::ParseDiagnostic error;
    if (!manifest_edit::locate(text, section, key, site, error)) {
        string reason = "cannot locate TOML edit safely";
        if (error.code == toml_native::ParseError::resource_limit)
            reason = "TOML edit resource limit exceeded";
        if (error.code == toml_native::ParseError::unsupported_scalar)
            reason = "unsupported scalar in TOML edit";
        fail("toml", "cx.toml:" + std::to_string(error.point.line) + ":" +
                         std::to_string(error.point.column) + ": " + reason);
    }
    string out = text;
    string nl = text.contains("\r\n") ? "\r\n" : "\n";
    string line = value.is_null() ? "" : toml_key(key) + " = " + literal(value) + nl;
    if (!site.present) {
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
    const bool add_nested = site.nested && value.is_object();
    if (add_nested) {
        // Never insert into an implicit parent's first child.
        if (!out.ends_with('\n'))
            out += nl;
        out += nl + "[" + toml_key(section) + "." + toml_key(key) + "]" + nl;
        for (auto &[field, v] : value.items())
            out += toml_key(field) + " = " + literal(v) + nl;
    } else if (site.origin == TableOrigin::inline_table) {
        out.replace(site.section.begin, site.section.end - site.section.begin,
                    literal(expected.at(section)));
    } else if (value.is_null()) {
        // Tree order can differ from source order. Copy untouched intervals
        // once, including comments between interleaved declarations.
        std::map<size_t, size_t> ranges;
        for (auto range : site.removal)
            ranges.emplace(range.begin, range.end);
        out.clear();
        size_t cursor = 0;
        for (auto [from, to] : ranges) {
            if (from < cursor || from >= to || to > text.size())
                fail("toml", "invalid dependency edit range");
            out.append(text, cursor, from - cursor);
            cursor = to;
        }
        out.append(text, cursor);
        // An explicit table survives removal of the last entry. A dotted or
        // implicit parent may disappear together with its last declaration.
        if (expected.at(section).empty() && !parse_toml(out, "cx.toml").contains(section))
            expected.erase(section);
    } else if (site.origin == TableOrigin::explicit_header) {
        auto next = out.find('\n', site.section.end);
        if (next == string::npos)
            out += nl + line;
        else
            out.insert(next + 1, line);
    } else if (site.origin == TableOrigin::dotted || site.origin == TableOrigin::implicit_header) {
        // An implicit parent may first appear under an unrelated table.
        // A dotted assignment at the root also makes its removal reversible.
        auto pos = site.origin == TableOrigin::dotted ? site.section.begin : 0;
        auto start = pos ? out.rfind('\n', pos - 1) : string::npos;
        size_t first = start == string::npos ? (text.starts_with("\xEF\xBB\xBF") ? 3 : 0)
                                             : start + 1;
        out.insert(first, toml_key(section) + "." + line);
    }
    if (parse_toml(out, "edited cx.toml") != expected) {
        if (add_nested)
            fail("toml", "unsafe nested dependency edit");
        fail("toml", "refusing an edit that would change unrelated fields. Use a separate [" +
                         section + "] table.");
    }
    return out;
}
} // namespace cx
