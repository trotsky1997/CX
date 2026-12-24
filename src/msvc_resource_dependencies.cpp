// SPDX-License-Identifier: Apache-2.0
#include "msvc_resource_dependencies.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {
namespace {
constexpr std::uintmax_t kMaxBytes = 16u * 1024u * 1024u;
using std::string;
using std::string_view;

[[noreturn]] void bad(const string& code, const string& message) { fail(code, message); }

struct Token { string text; std::size_t line; std::size_t column; bool quoted; };

bool ident_char(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }

// Tokenize while removing both comment forms. Strings stay intact, so comment
// markers inside quoted filenames are never mistaken for comments.
std::vector<Token> lex(string_view text) {
    std::vector<Token> out;
    std::size_t i = 0, line = 1, col = 1;
    auto advance = [&](char c) { if (c == '\n') { ++line; col = 1; } else ++col; ++i; };
    while (i < text.size()) {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c))) { advance(c); continue; }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') advance(text[i]);
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            advance('/'); advance('*');
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/')) advance(text[i]);
            if (i + 1 < text.size()) { advance('*'); advance('/'); }
            continue;
        }
        const auto start = i, start_line = line, start_col = col;
        if (c == '"') {
            advance(c); string value; bool closed = false;
            while (i < text.size()) {
                char x = text[i];
                if (x == '"') { advance(x); closed = true; break; }
                if (x == '\\' && i + 1 < text.size() && (text[i + 1] == '\\' || text[i + 1] == '"')) {
                    advance(x); x = text[i]; value.push_back(x); advance(x); continue;
                }
                value.push_back(x); advance(x);
            }
            out.push_back({closed ? value : string(text.substr(start, i - start)), start_line, start_col, true});
            continue;
        }
        if (ident_char(static_cast<unsigned char>(c))) {
            while (i < text.size() && ident_char(static_cast<unsigned char>(text[i]))) advance(text[i]);
            out.push_back({string(text.substr(start, i - start)), start_line, start_col, false});
            continue;
        }
        advance(c);
        out.push_back({string(1, c), start_line, start_col, false});
    }
    return out;
}

string fold(string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

Path normalized(const string& value, const Path& base) {
    Path p = path(value);
    return (p.is_absolute() ? p : base / p).lexically_normal();
}

Json position(const Token& t) { return Json{{"line", t.line}, {"column", t.column}}; }

Json read_file(const Path& source) {
    std::error_code ec;
    const auto size = fs::file_size(source, ec);
    if (ec) bad("msvc_resource_read", "cannot read resource source '" + u8(source) + "': " + ec.message());
    if (size > kMaxBytes) bad("msvc_resource_limit", "resource source exceeds the 16 MiB limit: '" + u8(source) + "'");
    std::ifstream in(source, std::ios::binary);
    if (!in) bad("msvc_resource_read", "cannot open resource source '" + u8(source) + "'");
    string data(static_cast<std::size_t>(size), '\0');
    if (size && (!in.read(data.data(), static_cast<std::streamsize>(size)) || static_cast<std::size_t>(in.gcount()) != size))
        bad("msvc_resource_read", "resource source changed or ended while reading: '" + u8(source) + "'");
    return data;
}

struct Extractor {
    Path source;
    std::vector<Path> dirs;
    Json includes = Json::array(), resources = Json::array(), diagnostics = Json::array();
    std::set<string> seen_includes, seen_resources;

    void add(Json& out, std::set<string>& seen, const Path& p) {
        const string value = u8(p);
        if (seen.insert(value).second) out.push_back(value);
    }
    void issue(const Token& t, const string& kind, const string& spelling, const string& reason) {
        diagnostics.push_back({{"kind", kind}, {"path", spelling}, {"reason", reason}, {"position", position(t)}});
    }
    void dependency(const Token& t, const string& kind) {
        if (t.text.empty()) { issue(t, kind, t.text, "empty path"); return; }
        if (!t.quoted) { issue(t, kind, t.text, "macro or unquoted path is unsupported"); return; }
        Path candidate = normalized(t.text, source.parent_path());
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec) && !ec) { add(resources, seen_resources, candidate); return; }
        // A relative spelling is searched beside the source first, then only in
        // the explicitly supplied directories, in caller order.
        if (!path(t.text).is_absolute()) {
            for (const auto& dir : dirs) {
                candidate = (dir / path(t.text)).lexically_normal();
                ec.clear();
                if (fs::is_regular_file(candidate, ec) && !ec) { add(resources, seen_resources, candidate); return; }
            }
        }
        issue(t, kind, t.text, "file not found in the source directory or explicit search directories");
    }
};

} // namespace

Json resource_dependencies(const Path& input_source, const Json& search_directories) {
    if (!search_directories.is_array()) bad("msvc_resource_shape", "search_directories must be an array");
    Extractor x; x.source = fs::absolute(input_source).lexically_normal();
    for (std::size_t i = 0; i < search_directories.size(); ++i) {
        if (!search_directories[i].is_string() || search_directories[i].get<string>().empty())
            bad("msvc_resource_type", "search_directories[" + std::to_string(i) + "] must be a non-empty string");
        x.dirs.push_back(normalized(search_directories[i].get<string>(), x.source.parent_path()));
    }
    const string bytes = read_file(x.source).get<string>();
    const auto tokens = lex(bytes);
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& t = tokens[i];
        if (t.text == "#") {
            if (i + 2 < tokens.size() && fold(tokens[i + 1].text) == "INCLUDE") {
                const Token& arg = tokens[i + 2];
                if (arg.quoted) {
                    Path found = normalized(arg.text, x.source.parent_path()); std::error_code ec;
                    bool ok = fs::is_regular_file(found, ec) && !ec;
                    if (!ok && !path(arg.text).is_absolute()) for (const auto& dir : x.dirs) {
                        found = (dir / path(arg.text)).lexically_normal(); ec.clear();
                        if (fs::is_regular_file(found, ec) && !ec) { ok = true; break; }
                    }
                    if (ok) x.add(x.includes, x.seen_includes, found);
                    else x.issue(arg, "include", arg.text, "file not found in the source directory or explicit search directories");
                } else x.issue(arg, "include", arg.text, "macro or angle-bracket include is unsupported");
            }
            continue;
        }
        const string keyword = fold(t.text);
        if (keyword != "ICON" && keyword != "BITMAP" && keyword != "CURSOR" && keyword != "RCDATA" && keyword != "MANIFEST") continue;
        // Resource declarations have an identifier followed by a type keyword
        // and a filename. A quoted filename is the only statically resolvable form.
        if (i + 1 < tokens.size() && tokens[i + 1].quoted) x.dependency(tokens[i + 1], keyword);
        else if (i + 1 < tokens.size() && tokens[i + 1].text != "BEGIN") x.issue(tokens[i + 1], keyword, tokens[i + 1].text, "macro or non-literal resource path is unsupported");
    }
    return Json{{"format", "cx-msvc-resource-dependencies/1"}, {"source", u8(x.source)},
                {"includes", std::move(x.includes)}, {"resources", std::move(x.resources)},
                {"diagnostics", std::move(x.diagnostics)}};
}
Json resource_dependency_closure(const Path& source, const Json& search_directories) {
    const auto root = fs::absolute(source).lexically_normal();
    if (!search_directories.is_array()) bad("msvc_resource_shape", "search_directories must be an array");
    Json search = Json::array();
    for (const auto& directory : search_directories) {
        if (!directory.is_string() || directory.get_ref<const string&>().empty())
            bad("msvc_resource_type", "resource search directory must be nonempty text");
        search.push_back(u8(normalized(directory.get<string>(), root.parent_path())));
    }
    Json inputs = Json::array(), files = Json::array(), diagnostics = Json::array();
    std::vector<Path> pending{root};
    std::set<string> visited, input_names;
    std::uintmax_t bytes = 0;
    for (std::size_t next = 0; next < pending.size(); ++next) {
        const auto current = pending[next];
        const auto name = u8(current);
        if (!visited.insert(name).second) continue;
        if (visited.size() > 4096) bad("msvc_resource_limit", "resource include graph exceeds 4096 files");
        std::error_code ec;
        const auto size = fs::file_size(current, ec);
        if (ec || size > 64u*1024u*1024u - bytes) bad("msvc_resource_limit", "resource include graph is unreadable or exceeds 64 MiB: " + name);
        bytes += size;
        auto report = resource_dependencies(current, search);
        for (auto issue : report.at("diagnostics")) {
            issue["source"] = name; diagnostics.push_back(std::move(issue));
        }
        for (const char* field : {"includes", "resources"}) for (const auto& value : report.at(field))
            if (input_names.insert(value.get<string>()).second) inputs.push_back(value);
        for (const auto& include : report.at("includes")) pending.push_back(path(include.get<string>()));
        files.push_back(std::move(report));
    }
    return {{"format", "cx-msvc-resource-graph/1"}, {"source", u8(root)}, {"inputs", inputs}, {"files", files},
        {"diagnostics", diagnostics}, {"preprocessing", "not-evaluated"}, {"complete", false}};
}
} // namespace cx::msvc
