// SPDX-License-Identifier: Apache-2.0
#include "editor_dependency_changes.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <cctype>
#include <functional>
#include <limits>
#include <map>
#include <set>
namespace cx::editor {
namespace {
string local_uri(const Json& value, const Path& directory = {}) {
    if (!value.is_string() || value.get_ref<const string&>().empty()) return {};
    const auto text = value.get<string>();
    if (text.find('\0') != string::npos || text.starts_with("//") || text.starts_with("\\\\")) return {};
    if (text.starts_with("file:")) {
        try { return document_uri_key(document_file_uri(document_file_path(text))); }
        catch (const std::exception&) { return {}; }
    }
    if (text.find("://") != string::npos) return {};
    const auto source = path(text);
    if (source.is_relative() && directory.empty()) return {};
    return document_uri_key(document_file_uri(source.is_absolute() ? source : directory / source));
}
bool workspace_path(const Session& session, const string& uri) {
    const auto root = document_uri_key(document_file_uri(session.root));
    return uri == root || uri.starts_with(root.ends_with('/') ? root : root + "/");
}
bool source_file(const Path& file) {
    auto extension = u8(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    static const std::set<string> extensions{".c", ".cc", ".cpp", ".cxx", ".cpp2", ".cppm", ".ixx", ".h", ".hh", ".hpp", ".hxx", ".inc", ".inl", ".py", ".pyi"};
    return extensions.contains(extension);
}
}
Json editor_dependency_changes(Session& session, const Json& changes, bool advance_snapshot) {
    if (!changes.is_array() || changes.size() > 4096) throw RpcFault(-32602, "File changes require a bounded array");
    std::map<string, std::set<string>> dependents;
    std::set<string> tracked, changed, affected;
    const auto edge = [&](const string& owner, const Json& dependency, const Path& directory) {
        const auto input = local_uri(dependency, directory); if (!owner.empty() && !input.empty()) { dependents[input].insert(owner); tracked.insert(input); tracked.insert(owner); }
    };
    for (const auto& [uri, ignored] : session.documents.items()) { (void)ignored; tracked.insert(document_uri_key(uri)); }
    if (session.provider_facts.contains("dependencyGraph") && session.provider_facts.at("dependencyGraph").is_array())
        for (const auto& row : session.provider_facts.at("dependencyGraph")) if (row.is_object() && row.contains("uri")) {
            const auto owner = local_uri(row.at("uri"), session.root);
            if (!owner.empty() && row.contains("dependencies") && row.at("dependencies").is_array()) for (const auto& item : row.at("dependencies")) edge(owner, item, session.root);
        }
    if (session.provider_facts.contains("documents") && session.provider_facts.at("documents").is_object())
        for (const auto& [uri, facts] : session.provider_facts.at("documents").items()) {
            const auto owner = document_uri_key(uri); tracked.insert(owner);
            if (facts.contains("imports") && facts.at("imports").is_array()) for (const auto& item : facts.at("imports")) if (item.is_object())
                for (const char* field : {"resolvedUri", "resolvedURI"}) if (item.contains(field)) edge(owner, item.at(field), session.root);
        }
    if (session.provider_facts.contains("sourceMaps") && session.provider_facts.at("sourceMaps").is_array())
        for (const auto& item : session.provider_facts.at("sourceMaps")) if (item.is_object() && item.contains("generatedUri") && item.contains("originalUri"))
            edge(local_uri(item.at("generatedUri"), session.root), item.at("originalUri"), session.root);
    for (const auto& project : session.project_context.value("projects", Json::array()))
        for (const auto& context : project.value("contexts", Json::array())) if (context.is_object() && context.contains("uri")) {
            const auto owner = local_uri(context.at("uri"), session.root);
            const auto directory = path(context.value("directory", u8(session.root)));
            for (const char* field : {"dependencies", "generatedInputs", "inputs"}) if (context.contains(field) && context.at(field).is_array())
                for (const auto& input : context.at(field)) edge(owner, input, directory);
            for (const char* field : {"originalSource", "sourceMap", "generatedSource"}) if (context.contains(field)) edge(owner, context.at(field), directory);
        }
    bool project_changed = false, relevant = false;
    for (const auto& item : changes) {
        if (!item.is_object() || !item.contains("uri")) throw RpcFault(-32602, "File change requires a local URI");
        const auto uri = local_uri(item.at("uri"), session.root); if (uri.empty()) throw RpcFault(-32602, "Only explicit local file changes are supported");
        const auto file = document_file_path(uri);
        const auto name = u8(file.filename());
        const bool project = workspace_path(session, uri) && (name == "cx.toml" || name == "cx.lock" || name == "compile_commands.json" || name == "cxc-compile-facts.json");
        project_changed = project_changed || project;
        if (project || tracked.contains(uri) || dependents.contains(uri) || (workspace_path(session, uri) && source_file(file))) { changed.insert(uri); relevant = true; }
    }
    affected = changed;
    for (bool advanced = true; advanced;) {
        advanced = false;
        const auto frontier = affected;
        for (const auto& uri : frontier) if (const auto found = dependents.find(uri); found != dependents.end()) for (const auto& owner : found->second)
            advanced = affected.insert(owner).second || advanced;
    }
    Json closure = Json::array(); for (const auto& uri : affected) closure.push_back(uri);
    if (relevant) {
        if (advance_snapshot) {
            if (session.snapshot == (std::numeric_limits<std::uint64_t>::max)()) throw RpcFault(-32603, "Workspace snapshot exhausted");
            ++session.snapshot;
        }
        session.provider_facts = Json::object(); session.facts = Json::object(); session.local_documents = Json::object();
        session.analyzer_materials = Json::array();
        session.semantic_tokens.clear(); session.workspace_diagnostic_results = Json::object();
    }
    return {{"changed", relevant}, {"projectChanged", project_changed}, {"snapshot", session.snapshot},
        {"dependencyClosure", closure}, {"invalidationScope", relevant ? "conservative-workspace-derived-facts" : "untracked-change"}};
}
Json editor_file_operations(Session& session, const string& method, const Json& params) {
    if (!params.is_object() || !params.contains("files") || !params.at("files").is_array() || params.at("files").size() > 1024)
        throw RpcFault(-32602, "File operation requires a bounded files array");
    const bool rename = method == "workspace/didRenameFiles", remove = method == "workspace/didDeleteFiles";
    if (!rename && !remove && method != "workspace/didCreateFiles") throw RpcFault(-32601, "Unsupported file operation");
    Json changes = Json::array(); std::vector<std::pair<string, string>> moves;
    std::set<string> old_names, new_names;
    for (const auto& file : params.at("files")) {
        if (!file.is_object()) throw RpcFault(-32602, "File descriptor must be an object");
        if (rename) {
            const auto before = file.contains("oldUri") ? local_uri(file.at("oldUri")) : string{};
            const auto after = file.contains("newUri") ? local_uri(file.at("newUri")) : string{};
            if (before.empty() || after.empty()) throw RpcFault(-32602, "Rename requires explicit local oldUri/newUri");
            if (!old_names.insert(before).second || !new_names.insert(after).second) throw RpcFault(-32602, "Rename batch contains duplicate source or target identities");
            if (before != after && editor_document(session.documents, before) && editor_document(session.documents, after)) throw RpcFault(-32602, "Rename would replace another open document");
            moves.emplace_back(before, after); changes.push_back({{"uri", before}, {"type", 3}}); changes.push_back({{"uri", after}, {"type", 1}});
        } else {
            const auto uri = file.contains("uri") ? local_uri(file.at("uri")) : string{};
            if (uri.empty()) throw RpcFault(-32602, "File operation requires an explicit local URI");
            changes.push_back({{"uri", uri}, {"type", remove ? 3 : 1}});
        }
    }
    auto result = editor_dependency_changes(session, changes);
    for (const auto& [before, after] : moves) {
        for (auto it = session.documents.begin(); it != session.documents.end(); ++it) if (document_uri_key(it.key()) == before) {
            auto document = it.value(); session.documents.erase(it); document["uri"] = after; document["fileDeleted"] = false; session.documents[after] = std::move(document); break;
        }
    }
    if (!rename) for (const auto& change : changes) for (auto& [uri, document] : session.documents.items())
        if (Json(document_uri_key(uri)) == change.at("uri")) document["fileDeleted"] = remove;
    result["diskMutated"] = false; return result;
}
}
