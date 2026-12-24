// SPDX-License-Identifier: Apache-2.0
#include "catalog_xmake_version_coordinates.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <utility>

namespace cx::upstream_native {
namespace {

struct Token {
    enum Kind { word, quoted, symbol, opaque } kind;
    string value;
};

bool identifier_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// Recognize Lua long brackets, including their optional equals signs.
bool long_bracket(const string& s, std::size_t pos, std::size_t& end) {
    if (pos >= s.size() || s[pos] != '[') return false;
    std::size_t i = pos + 1;
    while (i < s.size() && s[i] == '=') ++i;
    if (i >= s.size() || s[i] != '[') return false;
    const string close = "]" + s.substr(pos + 1, i - pos - 1) + "]";
    const auto found = s.find(close, i + 1);
    end = found == string::npos ? s.size() : found + close.size();
    return true;
}

std::vector<Token> tokenize(const string& s) {
    std::vector<Token> out;
    for (std::size_t i = 0; i < s.size();) {
        if (std::isspace(static_cast<unsigned char>(s[i]))) { ++i; continue; }
        if (s[i] == '-' && i + 1 < s.size() && s[i + 1] == '-') {
            i += 2;
            std::size_t end = i;
            if (long_bracket(s, i, end)) i = end;
            else while (i < s.size() && s[i] != '\n') ++i;
            continue;
        }
        std::size_t end = i;
        if (long_bracket(s, i, end)) {
            out.push_back({Token::opaque, s.substr(i, end - i)});
            i = end;
            continue;
        }
        if (s[i] == '\'' || s[i] == '"') {
            const char quote = s[i++];
            string value;
            bool closed = false, supported = true;
            while (i < s.size()) {
                char c = s[i++];
                if (c == quote) { closed = true; break; }
                if (c == '\\' && i < s.size()) {
                    c = s[i++];
                    switch (c) {
                    case 'n': value += '\n'; break;
                    case 'r': value += '\r'; break;
                    case 't': value += '\t'; break;
                    case '\\': case '\'': case '"': value += c; break;
                    default: supported = false; break;
                    }
                } else value += c;
            }
            out.push_back({closed && supported ? Token::quoted : Token::opaque, std::move(value)});
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(s[i])) || s[i] == '_') {
            const auto begin = i++;
            while (i < s.size() && identifier_char(s[i])) ++i;
            out.push_back({Token::word, s.substr(begin, i - begin)});
        } else out.push_back({Token::symbol, s.substr(i++, 1)});
    }
    return out;
}

bool symbol_is(const Token& t, const char* s) {
    return t.kind == Token::symbol && t.value == s;
}

bool manifest_name(const string& path, string& name) {
    const string prefix = "packages/", suffix = "/xmake.lua";
    if (path.size() <= prefix.size() + suffix.size() ||
        path.compare(0, prefix.size(), prefix) != 0 ||
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
    const auto slash = path.find('/', prefix.size());
    const auto end = path.size() - suffix.size();
    if (slash == string::npos || slash == prefix.size() || slash + 1 >= end) return false;
    name = path.substr(slash + 1, end - slash - 1);
    return name.find('/') == string::npos;
}

bool declaration_name(const string& name) {
    return name == "includes" || name == "add_options" || name == "add_configs" ||
           name == "add_deps" || name == "set_plat" || name == "set_arch" ||
           name == "add_includedirs" || name == "add_versions";
}

struct Declarations {
    Json entries = Json::array();
    std::size_t dynamic = 0;
};

// Preserve declaration boundaries and conditional context. Expressions and
// table arguments are marked as unevaluated, never interpreted as values.
Declarations declarations(const string& source) {
    const auto tokens = tokenize(source);
    Declarations result;
    std::vector<string> blocks;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& t = tokens[i];
        if (t.kind != Token::word) continue;
        if (t.value == "end" || t.value == "until") {
            if (!blocks.empty()) blocks.pop_back();
            continue;
        }
        if (t.value == "if" || t.value == "for" || t.value == "while" ||
            t.value == "function" || t.value == "repeat") {
            blocks.push_back(t.value);
            continue;
        }
        if (t.value == "do" && (blocks.empty() ||
            (blocks.back() != "for" && blocks.back() != "while"))) {
            blocks.push_back(t.value);
            continue;
        }
        if (!declaration_name(t.value) || i + 1 >= tokens.size() || !symbol_is(tokens[i + 1], "(")) continue;
        // Ignore member calls such as object.add_options(...).
        if (i && (symbol_is(tokens[i - 1], ".") || symbol_is(tokens[i - 1], ":"))) continue;
        Json args = Json::array();
        std::vector<Token> arg;
        int depth = 0;
        bool closed = false, dynamic = false;
        auto append = [&]() {
            if (arg.size() == 1 && arg[0].kind == Token::quoted) args.push_back(arg[0].value);
            else { args.push_back(nullptr); dynamic = true; }
            arg.clear();
        };
        std::size_t j = i + 2;
        for (; j < tokens.size(); ++j) {
            const auto& x = tokens[j];
            if (symbol_is(x, ")") && depth == 0) {
                if (!arg.empty()) append();
                closed = true;
                break;
            }
            if (symbol_is(x, ",") && depth == 0) { append(); continue; }
            if (symbol_is(x, "(") || symbol_is(x, "{") || symbol_is(x, "[")) ++depth;
            if (symbol_is(x, ")") || symbol_is(x, "}") || symbol_is(x, "]")) --depth;
            arg.push_back(x);
        }
        if (!closed) { ++result.dynamic; continue; }
        if (dynamic) ++result.dynamic;
        result.entries.push_back({{"call", t.value}, {"arguments", std::move(args)},
            {"conditional", !blocks.empty()}, {"blocks", blocks}, {"dynamic", dynamic}});
        i = j;
    }
    return result;
}

void attach_coverage(CollectionResult& result, const string& mode, std::size_t manifests,
                     std::size_t dynamic, std::size_t ambiguous) {
    if (!result.coverage.is_object()) result.coverage = Json::object();
    result.coverage["xmake_version_coordinates"] = {
        {"scope", mode}, {"manifests", manifests}, {"dynamic_declarations", dynamic},
        {"ambiguous_package_paths", ambiguous}, {"lua_executed", false},
        {"remote_requests", false}, {"history_inferred", false}};
}

} // namespace

CollectionResult collect_xmake_version_coordinates(const CollectionInput& input, const Bounds& bounds) {
    auto result = collect_xmake(input, bounds);
    struct Material { string path; Declarations declarations; };
    std::map<string, std::vector<Material>> materials;
    std::size_t manifests = 0, dynamic = 0, ambiguous = 0;
    for (const auto& [path, source] : input.documents) {
        string name;
        if (!manifest_name(path, name)) continue;
        auto parsed = declarations(source);
        dynamic += parsed.dynamic;
        ++manifests;
        materials[name].push_back({path, std::move(parsed)});
    }
    for (const auto& entry : materials) if (entry.second.size() > 1) ++ambiguous;
    for (auto& record : result.records) {
        if (!record.is_object() || !record.contains("identity") || !record["identity"].is_object()) continue;
        const auto& identity = record["identity"];
        if (!identity.contains("name") || !identity["name"].is_string()) continue;
        const auto it = materials.find(identity["name"].get<string>());
        // A package name alone cannot identify which of several paths supplied it.
        if (it == materials.end() || it->second.size() != 1) continue;
        if (!record.contains("package") || !record["package"].is_object()) continue;
        auto& package = record["package"];
        if (!package.contains("metadata") || package["metadata"].is_null()) package["metadata"] = Json::object();
        if (!package["metadata"].is_object()) continue;
        package["metadata"]["xmake_source_declarations"] = {
            {"path", it->second.front().path}, {"declarations", it->second.front().declarations.entries}};
    }
    attach_coverage(result, "supplied_manifest_sources", manifests, dynamic, ambiguous);
    return result;
}

CollectionResult collect_xmake_version_coordinates(const CollectionInput& input,
        const std::vector<XmakeVersionCoordinate>& coordinates, const Bounds& bounds) {
    CollectionBuilder builder(input, "xmake", bounds);
    for (const auto& coordinate : coordinates) {
        if (coordinate.name.empty() || coordinate.version.empty() || coordinate.native_id.empty()) {
            builder.issue(coordinate.source_path, "xmake_coordinate_incomplete",
                          "A collected coordinate requires a name, version and native id");
            continue;
        }
        builder.add(coordinate.name, coordinate.version, coordinate.native_id, coordinate.revision,
                    coordinate.variant, coordinate.dependencies, coordinate.metadata, coordinate.source_path);
    }
    auto result = builder.finish("supplied_structured_coordinates", false);
    attach_coverage(result, "supplied_structured_coordinates", 0, 0, 0);
    return result;
}

} // namespace cx::upstream_native
