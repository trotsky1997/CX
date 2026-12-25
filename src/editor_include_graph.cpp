// SPDX-License-Identifier: Apache-2.0
#include "editor_include_graph.hpp"
#include "editor_protocol.hpp"
#include "editor_current.hpp"
#include "editor_workspace_edits.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>
#include <vector>

namespace cx::editor {
namespace {
struct PositionMap {
    const string& text;
    explicit PositionMap(const string& value) : text(value) {}
    Json range(std::size_t begin, std::size_t end) const {
        return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
    }
};
string clean_path(string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    while (value.starts_with("./")) value.erase(0, 2);
    std::vector<string> parts;
    std::size_t start = 0;
    while (start <= value.size()) {
        const auto end = value.find('/', start);
        const auto part = value.substr(start, end == string::npos ? string::npos : end - start);
        if (part == "..") { if (!parts.empty() && parts.back() != "..") parts.pop_back(); else parts.push_back(part); }
        else if (!part.empty() && part != ".") parts.push_back(part);
        if (end == string::npos) break;
        start = end + 1;
    }
    string result;
    for (const auto& part : parts) { if (!result.empty()) result += '/'; result += part; }
    return result;
}
string parent_path(const string& path) {
    const auto slash = path.find_last_of('/');
    return slash == string::npos ? string{} : path.substr(0, slash);
}
bool ident_start(unsigned char c) { return std::isalpha(c) || c == '_' || c >= 0x80; }
bool ident_char(unsigned char c) { return ident_start(c) || std::isdigit(c); }
struct Ref {
    string spelling, kind;
    std::size_t begin, end;
    bool local_first = true;
    std::size_t spelling_begin = 0, spelling_end = 0;
};
// Complete same-physical-line block comments can separate lexical tokens
// like whitespace; do not infer cross-line preprocessing.
std::size_t skip_inline_space(const string& text, std::size_t at, std::size_t limit) {
    while (at < limit) {
        if (std::isspace(static_cast<unsigned char>(text[at]))) { ++at; continue; }
        if (text.compare(at, 2, "/*") != 0) break;
        const auto close = text.find("*/", at + 2);
        if (close == string::npos || close + 2 > limit) return limit;
        at = close + 2;
    }
    return at;
}
std::vector<Ref> scan(const string& text) {
    std::vector<Ref> refs;
    bool block = false;
    string raw_close;
    bool continued = false, continued_preprocessor = false, continued_comment = false;
    for (std::size_t line = 0; line < text.size();) {
        const auto line_end = text.find_first_of("\r\n", line);
        const auto limit = line_end == string::npos ? text.size() : line_end;
        const auto first = !line && text.starts_with("\xef\xbb\xbf") ? 3 : line;
        bool directive_start = !continued && raw_close.empty();
        bool preprocessor_line = continued_preprocessor;
        bool line_comment = continued_comment;
        for (std::size_t i = first; !line_comment && i < limit;) {
            if (!raw_close.empty()) {
                const auto end = text.find(raw_close, i);
                if (end == string::npos || end >= limit) { i = limit; continue; }
                i = end + raw_close.size(); raw_close.clear(); continue;
            }
            if (block) { const auto e = text.find("*/", i); if (e == string::npos || e >= limit) { i = limit; continue; } block = false; i = e + 2; continue; }
            if (text.compare(i, 2, "//") == 0) { line_comment = true; break; }
            if (text.compare(i, 2, "/*") == 0) { block = true; i += 2; continue; }
            if (std::isspace(static_cast<unsigned char>(text[i]))) { ++i; continue; }
            if (directive_start && text[i] == '#') {
                preprocessor_line = true;
                std::size_t p = skip_inline_space(text, i + 1, limit);
                if (text.compare(p, 7, "include") == 0 && (p + 7 == limit || !ident_char(static_cast<unsigned char>(text[p + 7])))) {
                    p = skip_inline_space(text, p + 7, limit);
                    if (p < limit && (text[p] == '"' || text[p] == '<')) {
                        const char close = text[p] == '"' ? '"' : '>';
                        const auto begin = p; const auto name_begin = ++p;
                        while (p < limit && text[p] != close) ++p;
                        if (p < limit) refs.push_back({text.substr(name_begin, p - name_begin), "include", begin, p + 1, close == '"', name_begin, p});
                    }
                }
            }
            directive_start = false;
            bool raw = false;
            for (const string prefix : {"R\"", "u8R\"", "uR\"", "UR\"", "LR\""}) {
                if (text.compare(i, prefix.size(), prefix) != 0) continue;
                const auto delimiter = i + prefix.size(), open = text.find('(', delimiter);
                if (open == string::npos || open - delimiter > 16) continue;
                raw_close = ")" + text.substr(delimiter, open - delimiter) + "\"";
                i = open + 1; raw = true; break;
            }
            if (raw) continue;
            if (text[i] == '\'' || text[i] == '"') { const char q = text[i++]; while (i < limit) { if (text[i] == '\\' && i + 1 < limit) i += 2; else if (text[i++] == q) break; } continue; }
            if (ident_start(static_cast<unsigned char>(text[i]))) {
                const auto begin = i++;
                while (i < limit && ident_char(static_cast<unsigned char>(text[i]))) ++i;
                // Macro/directive text is not a source-level module statement.
                // Keep lexing opaque comments/literals, but do not emit module
                // edges from directive bodies or their continued lines.
                if (preprocessor_line) continue;
                const bool declaration = text.compare(begin, i - begin, "module") == 0;
                if (!declaration && text.compare(begin, i - begin, "import") != 0) continue;
                auto p = skip_inline_space(text, i, limit);
                if (!declaration && p < limit && (text[p] == '"' || text[p] == '<')) {
                    const char close = text[p] == '"' ? '"' : '>';
                    const auto name_begin = ++p; while (p < limit && text[p] != close) ++p;
                    if (p < limit) { const auto end_name = p++; p = skip_inline_space(text, p, limit); if (p < limit && text[p] == ';') refs.push_back({text.substr(name_begin, end_name - name_begin), "header-import", begin, p + 1, close == '"', name_begin, end_name}); }
                } else if (p < limit && (ident_start(static_cast<unsigned char>(text[p])) || text[p] == ':')) {
                    const auto name_begin = p; while (p < limit && (ident_char(static_cast<unsigned char>(text[p])) || text[p] == '.' || text[p] == ':')) ++p;
                    auto end_name = p; p = skip_inline_space(text, p, limit);
                    if (p < limit && text[p] == ';') refs.push_back({text.substr(name_begin, end_name - name_begin), declaration ? "module-declaration" : "module-import", begin, p + 1, false});
                }
                continue;
            }
            ++i;
        }
        // Treat CRLF as one ending, just like position_offset; lone CR
        // also starts a new physical directive line.
        continued = limit > line && text[limit - 1] == '\\';
        continued_preprocessor = continued && preprocessor_line;
        // A physical line splice extends // through the following line
        // before tokenization; its import/module spellings stay comment text.
        continued_comment = continued && line_comment;
        if (line_end == string::npos) line = text.size();
        else {
            line = line_end + 1;
            if (text[line_end] == '\r' && line < text.size() && text[line] == '\n') ++line;
        }
    }
    return refs;
}
}

Json editor_include_graph(const Json& documents, const Json& include_paths) {
    if (!documents.is_object() || (!include_paths.is_array() && !include_paths.is_null()))
        throw RpcFault(-32602, "documents must be an object and include_paths must be an array");
    struct Doc { string uri, path, text; std::vector<string> dirs, quote_dirs; };
    std::vector<Doc> docs;
    std::map<string, std::vector<std::size_t>> by_uri, by_path;
    for (auto it = documents.begin(); it != documents.end(); ++it) {
        if (!it.value().is_object() || !it.value().contains("text") || !it.value()["text"].is_string())
            throw RpcFault(-32602, "each document requires string text");
        Doc d{it.key(), clean_path(it.value().value("path", it.key())), it.value()["text"].get<string>(), {}, {}};
        if (it.value().contains("quoteIncludePaths") && it.value()["quoteIncludePaths"].is_array())
            for (const auto& dir : it.value()["quoteIncludePaths"]) if (dir.is_string()) d.quote_dirs.push_back(clean_path(dir.get<string>()));
        if (it.value().contains("includePaths") && it.value()["includePaths"].is_array())
            for (const auto& dir : it.value()["includePaths"]) if (dir.is_string()) d.dirs.push_back(clean_path(dir.get<string>()));
        by_uri[document_uri_key(d.uri)].push_back(docs.size());
        by_path[d.path].push_back(docs.size()); docs.push_back(std::move(d));
    }
    std::vector<string> global_dirs;
    if (include_paths.is_array()) for (const auto& dir : include_paths) if (dir.is_string()) global_dirs.push_back(clean_path(dir.get<string>()));
    Json edges = Json::array(), unresolved = Json::array(), dependents = Json::object();
    std::map<string, std::vector<std::size_t>> modules;
    std::map<string, std::set<string>> own_module;
    for (std::size_t index=0; index<docs.size(); ++index)
        for (const auto& ref : scan(docs[index].text)) if (ref.kind == "module-declaration") {
            // A private module fragment is not a new named module. Treat
            // other leading-colon declarations conservatively as unnamed.
            if (ref.spelling.starts_with(':')) continue;
            modules[ref.spelling].push_back(index);
            own_module[docs[index].uri].insert(ref.spelling);
        }
    for (const auto& d : docs) dependents[d.uri] = Json::array();
    for (const auto& d : docs) for (const auto& ref : scan(d.text)) {
        if (ref.kind == "module-declaration") continue;
        std::vector<string> candidates;
        if (ref.local_first) {
            candidates.push_back(clean_path(parent_path(d.path) + "/" + ref.spelling));
            for (const auto& dir : d.quote_dirs) candidates.push_back(clean_path(dir + "/" + ref.spelling));
        }
        for (const auto& dir : d.dirs) candidates.push_back(clean_path(dir + "/" + ref.spelling));
        for (const auto& dir : global_dirs) candidates.push_back(clean_path(dir + "/" + ref.spelling));
        std::optional<std::size_t> target;
        if (ref.kind == "module-import") {
            auto name = ref.spelling;
            if (name.starts_with(':') && own_module.contains(d.uri) && own_module.at(d.uri).size() == 1) {
                const auto& owner = *own_module.at(d.uri).begin();
                name = owner.substr(0, owner.find(':')) + name;
            }
            if (modules.contains(name) && modules.at(name).size() == 1) target = modules.at(name).front();
        } else {
            bool found_path = false;
            for (const auto& candidate : candidates) {
                const auto found = by_path.find(candidate);
                if (found == by_path.end()) continue;
                // A matching earlier candidate can be ambiguous. Do not
                // silently choose one document or skip to a later directory.
                found_path = true;
                if (found->second.size() == 1) target = found->second.front();
                break;
            }
            if (!found_path) {
                const auto found = by_uri.find(document_uri_key(ref.spelling));
                if (found != by_uri.end() && found->second.size() == 1)
                    target = found->second.front();
            }
        }
        Json item{{"from", d.uri}, {"spelling", ref.spelling}, {"kind", ref.kind}, {"range", PositionMap(d.text).range(ref.begin, ref.end)},
            {"provider", "cxlsp-source"}, {"active", nullptr}, {"resolution", "open-document-candidate"}};
        if (target) { item["to"] = docs[*target].uri; edges.push_back(item); dependents[docs[*target].uri].push_back(d.uri); }
        else { item["uri"] = d.uri; unresolved.push_back(item); }
    }
    for (auto it = dependents.begin(); it != dependents.end(); ++it) {
        auto& list = it.value(); std::sort(list.begin(), list.end()); list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    std::sort(edges.begin(), edges.end(), [](const Json& a, const Json& b) { return std::tie(a["from"], a["range"]["start"]["line"], a["range"]["start"]["character"], a["spelling"]) < std::tie(b["from"], b["range"]["start"]["line"], b["range"]["start"]["character"], b["spelling"]); });
    return {{"edges", edges}, {"unresolved", unresolved}, {"dependents", dependents}, {"provider", "cxlsp-source"}, {"compilerDependencies", false}};
}

Json rename_file_includes(const Session& session, const Json& params) {
    if (!params.is_object() || !params.contains("files") || !params.at("files").is_array() ||
        params.at("files").size() > 256)
        throw RpcFault(-32602, "File rename requires up to 256 entries");
    if (session.root.empty()) return nullptr;
    const auto workspace_file = [&](const string& uri) -> std::optional<Path> {
        try {
            const auto decoded = document_file_path(uri);
            const auto spelling = decoded.u8string();
            if (spelling.starts_with(u8"//") || spelling.starts_with(u8"\\\\")) return std::nullopt;
            const auto file = decoded.lexically_normal();
            if (file.is_absolute() && file != session.root && inside(session.root, file)) return file;
        } catch (const RpcFault&) {
            return std::nullopt;
        } catch (const fs::filesystem_error&) {
            return std::nullopt;
        }
        return std::nullopt;
    };
    const auto key = [](const Path& file) { return document_uri_key(document_file_uri(file)); };
    std::map<string, Path> moves;
    std::set<string> destinations;
    for (const auto& rename : params.at("files")) {
        if (!rename.is_object() || !rename.contains("oldUri") || !rename.at("oldUri").is_string() ||
            !rename.contains("newUri") || !rename.at("newUri").is_string())
            throw RpcFault(-32602, "File rename requires oldUri and newUri");
        const auto old = workspace_file(rename.at("oldUri").get<string>());
        const auto next = workspace_file(rename.at("newUri").get<string>());
        if (!old || !next || *old == *next) continue;
        if (!destinations.insert(key(*next)).second || !moves.emplace(key(*old), *next).second)
            throw RpcFault(-32602, "File rename contains a repeated source or destination");
    }
    if (moves.empty()) return nullptr;

    std::set<string> open_files;
    for (const auto& [uri, ignored] : session.documents.items()) {
        (void)ignored;
        if (const auto file = workspace_file(uri)) open_files.insert(key(*file));
    }
    Json changes = Json::array();
    for (const auto& [uri, document] : session.documents.items()) {
        const auto language = document.value("languageId", string{});
        if (language != "c" && language != "cpp" && language != "cpp2" && language != "c++") continue;
        const auto source = workspace_file(uri);
        if (!source) continue;
        const auto source_move = moves.find(key(*source));
        const auto future_parent = source_move == moves.end() ? source->parent_path() : source_move->second.parent_path();
        const auto& text = document.at("text").get_ref<const string&>();
        Json edits = Json::array();
        for (const auto& ref : scan(text)) {
            const bool quoted_header = ref.kind == "include" || (ref.kind == "header-import" && language != "c");
            if (!quoted_header || !ref.local_first || ref.spelling.empty() ||
                ref.spelling_begin >= ref.spelling_end) continue;
            auto spelling = ref.spelling;
            std::replace(spelling.begin(), spelling.end(), '\\', '/');
            const auto relative = path(spelling);
            if (relative.is_absolute() || relative.has_root_name()) continue;
            const auto target = (source->parent_path() / relative).lexically_normal();
            const auto target_key = key(target);
            const auto target_move = moves.find(target_key);
            if (target_move == moves.end() &&
                (future_parent == source->parent_path() || !open_files.contains(target_key))) continue;
            const auto& destination = target_move == moves.end() ? target : target_move->second;
            auto replacement = u8(destination.lexically_relative(future_parent));
            std::replace(replacement.begin(), replacement.end(), '\\', '/');
            if (replacement.empty() || replacement == "." || replacement == ref.spelling ||
                replacement.find_first_of("\r\n\"") != string::npos) continue;
            edits.push_back({{"range", PositionMap(text).range(ref.spelling_begin, ref.spelling_end)},
                             {"newText", std::move(replacement)}});
        }
        if (!edits.empty()) changes.push_back({{"textDocument", {{"uri", uri}, {"version", document.at("version")}}},
                                               {"edits", std::move(edits)}});
    }
    if (changes.empty()) return nullptr;
    const auto planned = plan_workspace_edit({{"documentChanges", std::move(changes)}}, session.documents);
    const auto workspace = session.client_capabilities.value("workspace", Json::object());
    const auto edits = workspace.is_object() ? workspace.value("workspaceEdit", Json::object()) : Json::object();
    if (edits.is_object() && edits.value("documentChanges", Json(false)) == true) return planned;
    Json simple = Json::object();
    for (const auto& change : planned.at("documentChanges"))
        simple[change.at("textDocument").at("uri").get<string>()] = change.at("edits");
    return {{"changes", std::move(simple)}};
}

Json include_graph(Session& session, const Json& params) {
    Json documents = session.documents;
    Json versions = Json::object();
    for (auto it = documents.begin(); it != documents.end(); ++it) {
        try { it.value()["path"] = u8(document_file_path(it.key())); }
        catch (const RpcFault&) { it.value()["path"] = it.key(); }
        versions[it.key()] = it.value().at("version");
    }
    Json paths = params.is_object() ? params.value("includePaths", Json::array()) : Json::array();
    if (session.project_context.contains("projects")) for (const auto& project : session.project_context["projects"])
        for (const auto& context : project.value("contexts", Json::array())) {
            if (!context.contains("arguments") || !context["arguments"].is_array()) continue;
            const auto selected = session.configuration.value("cxlsp", Json::object());
            bool active = true;
            for (const char* field : {"target", "profile"})
                if (selected.contains(field) && selected[field].is_string() && !selected[field].get_ref<const string&>().empty() &&
                    (!context.contains(field) || selected[field] != context[field])) active = false;
            if (!active) continue;
            const auto directory = path(context.value("directory", u8(session.root)));
            const auto args = context["arguments"].get<Strings>();
            for (std::size_t i=0; i<args.size(); ++i) {
                string value;
                const bool quote_only = args[i] == "-iquote";
                if ((args[i] == "-I" || args[i] == "-isystem" || quote_only) && i+1<args.size()) value = args[++i];
                else if (args[i].starts_with("-I") && args[i].size()>2) value = args[i].substr(2);
                if (!value.empty()) {
                    const auto supplied = path(value); const auto name = u8((supplied.is_absolute() ? supplied : directory/supplied).lexically_normal());
                    const auto* open = editor_document(documents, context.value("uri", string{}));
                    if (open) for (auto it=documents.begin(); it!=documents.end(); ++it)
                        if (&it.value() == open) it.value()[quote_only ? "quoteIncludePaths" : "includePaths"].push_back(name);
                }
            }
        }
    auto result = editor_include_graph(documents, paths);
    result["snapshot"] = session.snapshot; result["versions"] = std::move(versions);
    return result;
}
Json include_document_links(Session& session, const Json& params) {
    string uri; (void)current_editor_document(session, params, uri);
    const auto graph = include_graph(session, Json::object());
    Json links = Json::array();
    for (const auto& edge : graph["edges"]) if (document_uri_key(edge.at("from").get<string>()) == uri)
        links.push_back({{"range", edge["range"]}, {"target", edge["to"]}, {"tooltip", "Open document candidate; preprocessing activity is unknown"},
            {"data", {{"provider", "cxlsp-source"}, {"snapshot", session.snapshot}, {"kind", edge["kind"]}}}});
    return links;
}
} // namespace cx::editor
