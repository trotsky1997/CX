// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include "logging_config.hpp"
#include "editor_ipc.hpp"
#include "backend_extensions.hpp"
#include "pattern_consumers.hpp"
#include "editor_current.hpp"
#include "editor_implementation_targets.hpp"
#include "editor_tsp_import.hpp"
#include "editor_include_graph.hpp"
#include "editor_symbol_rename.hpp"
#include "editor_code_lens.hpp"
#include "editor_structure_ranges.hpp"
#include "editor_selection_ranges.hpp"
#include "editor_folding_ranges.hpp"
#include "editor_type_fact_hover.hpp"
#include "editor_signature_from_facts.hpp"
#include "editor_symbol_call_completion.hpp"
#include "editor_regex_completion.hpp"
#include "editor_workspace_edits.hpp"
#include "editor_call_hierarchy.hpp"
#include "editor_type_hierarchy.hpp"
#include "editor_inlay_hints.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include "editor_tsp_snapshot_invalidation.hpp"
#include "editor_semantic_range_tokens.hpp"
#include "editor_document_links.hpp"
#include "editor_workspace_symbol_resolve.hpp"
#include "editor_workspace_diagnostics.hpp"
#include "editor_project_context_selection.hpp"
#include "editor_dependency_changes.hpp"
#include "editor_hierarchical_symbols.hpp"
#include "editor_import_code_action.hpp"
#include "editor_native_constraint_query.hpp"
#include "editor_native_module_facts.hpp"
#include "editor_cxtsp.hpp"
#include "editor_analyzer.hpp"
#include "editor_project_refresh.hpp"
#include "editor_native_type_graph.hpp"
#include "editor_native_type_uses.hpp"
#include "editor_native_callable_signature.hpp"
#include "editor_native_type_decomposition.hpp"
#include "editor_analyzer_workspace_diagnostics.hpp"
#include "editor_native_type_alias_chain.hpp"
#include "editor_native_overload_set.hpp"
#include "editor_native_conversion_query.hpp"
#include "editor_msvc_report_context.hpp"
#include "editor_cpp2_type_occurrences.hpp"
#include "editor_lint_fix_action.hpp"
#include "editor_module_dependency_context.hpp"
#include "editor_cpp2_reverse_map.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <set>
#include <tuple>
#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

namespace cx::editor {
namespace {
bool local_path(const Path& value) {
    const auto text = u8(value);
    return !text.starts_with("//") && !text.starts_with("\\\\");
}
Json read_local_json(const Path& file) {
    if (!local_path(file)) throw RpcFault(-32602, "CXLSP accepts local metadata files only");
    std::error_code error;
    if (fs::is_symlink(file, error) || !fs::is_regular_file(file, error))
        throw RpcFault(-32602, "CXLSP metadata must be an ordinary local file", {{"path", u8(file)}});
    std::ifstream input(file, std::ios::binary);
    if (!input) throw RpcFault(-32602, "Cannot open CXLSP metadata", {{"path", u8(file)}});
    string data;
    std::array<char, 8192> chunk;
    while (input) {
        input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > 16u * 1024u * 1024u - data.size())
            throw RpcFault(-32602, "CXLSP metadata exceeds 16 MiB", {{"path", u8(file)}});
        data.append(chunk.data(), count);
    }
    if (!input.eof()) throw RpcFault(-32602, "Cannot finish reading CXLSP metadata");
    try { return Json::parse(data); }
    catch (const Json::exception&) { throw RpcFault(-32602, "CXLSP metadata is not JSON", {{"path", u8(file)}}); }
}
const Json* document_entry(const Json& documents, const string& uri) {
    if (!documents.is_object()) return nullptr;
    const auto key = document_uri_key(uri);
    for (auto it = documents.begin(); it != documents.end(); ++it)
        if (it.key() == uri || document_uri_key(it.key()) == key) return &it.value();
    return nullptr;
}
const Json* native_document(const Session& session, const string& uri, const Json& open) {
    const auto& provider = session.provider_facts;
    if (!provider.is_object() || !provider.contains("documents")) return nullptr;
    const auto* document = document_entry(provider["documents"], uri);
    if (!document || !document->is_object() || !document->contains("version") ||
        !open.contains("version") || (*document)["version"] != open["version"]) return nullptr;
    if (document->contains("pythonTypeRecords") && (!open.contains("text") ||
        !document->contains("sourceText") || document->at("sourceText") != open.at("text"))) return nullptr;
    return document;
}
const Json& open_document(const Session& session, const Json& params, string& uri) {
    if (!params.is_object() || !params.contains("textDocument") || !params["textDocument"].is_object() ||
        !params["textDocument"].contains("uri") || !params["textDocument"]["uri"].is_string())
        throw RpcFault(-32602, "CXLSP requires textDocument.uri");
    uri = params["textDocument"]["uri"].get<string>();
    const auto* document = document_entry(session.documents, uri);
    if (!document) throw RpcFault(-32602, "Document is not open", {{"uri", uri}});
    if (params["textDocument"].contains("version") && params["textDocument"]["version"] != (*document)["version"])
        throw RpcFault(-32802, "Document request version is stale", {{"uri", uri}, {"version", (*document)["version"]}});
    uri = document->value("uri", uri);
    return *document;
}
Json selected_context(const Session& session) {
    Json selected = Json::object();
    if (session.configuration.is_object() && session.configuration.contains("cxlsp") && session.configuration["cxlsp"].is_object())
        for (const char* field : {"target", "profile"})
            if (session.configuration["cxlsp"].contains(field)) selected[field] = session.configuration["cxlsp"][field];
    return selected;
}
Json compile_contexts(const Path& root, Json& limitations) {
    Json contexts = Json::array();
    for (const auto& relative : {Path(".cx/compile_commands.json"), Path("compile_commands.json")}) {
        const auto file = root / relative;
        std::error_code error;
        if (!fs::exists(file, error)) continue;
        try {
            const auto database = read_local_json(file);
            if (!database.is_array()) throw RpcFault(-32602, "Compile database must be an array");
            for (const auto& entry : database) {
                if (contexts.size() >= 4096) {
                    limitations.push_back({{"code", "compile_context_limit"}, {"path", u8(file)}}); break;
                }
                if (!entry.is_object() || !entry.contains("file") || !entry["file"].is_string()) continue;
                auto directory = path(entry.value("directory", u8(root)));
                if (directory.is_relative()) directory = root / directory;
                auto source = path(entry["file"].get<string>());
                if (source.is_relative()) source = directory / source;
                if (!local_path(directory) || !local_path(source)) continue;
                Json context{{"uri", document_file_uri(source)}, {"directory", u8(directory.lexically_normal())},
                    {"database", u8(file)}, {"origin", "existing-compile-database"}, {"executed", false}};
                for (const char* key : {"arguments", "command", "output", "target", "profile", "configuration", "dependencies", "generatedInputs", "inputs", "generatedSource", "originalSource", "sourceMap", "language"})
                    if (entry.contains(key)) context[key] = entry[key];
                contexts.push_back(std::move(context));
            }
            break;
        } catch (const std::exception&) {
            limitations.push_back({{"code", "compile_database_unavailable"}, {"path", u8(file)}});
        }
    }
    return contexts;
}
Json contexts_for_document(const Session& session, const string& uri) {
    Json found = Json::array();
    const auto key = document_uri_key(uri);
    const auto selected = selected_context(session);
    if (!session.project_context.contains("projects")) return found;
    for (const auto& project : session.project_context["projects"]) {
        for (const auto& context : project.value("contexts", Json::array())) {
            if (context.value("uri", string{}) != key && context.value("originalUri", string{}) != key) continue;
            bool active = true;
            for (const char* field : {"target", "profile"})
                if (selected.contains(field) && selected[field].is_string() && !selected[field].get_ref<const string&>().empty() &&
                    context.contains(field) && context[field] != selected[field]) active = false;
            if (selected.contains("profile") && selected.at("profile").is_string() && !selected.at("profile").get_ref<const string&>().empty() &&
                context.contains("configuration") && context.at("configuration") != selected.at("profile")) active = false;
            auto value = context; value["selected"] = active;
            found.push_back(std::move(value));
        }
    }
    return found;
}
const Json* occurrence_at(const Json& model, std::size_t offset) {
    if (!model.contains("occurrences")) return nullptr;
    const Json* boundary = nullptr;
    for (const auto& occurrence : model["occurrences"]) {
        const auto begin = occurrence["offset"].get<std::size_t>();
        const auto end = occurrence["end"].get<std::size_t>();
        if (begin <= offset && offset < end) return &occurrence;
        if (begin < offset && offset == end) boundary = &occurrence;
    }
    return boundary;
}
Json semantic_tokens(const Json& model, const string& result_id) {
    const auto& text = model["text"].get_ref<const string&>();
    std::vector<string> lines;
    std::size_t start = 0;
    do {
        const auto end = text.find('\n', start);
        const auto size = end == string::npos ? text.size() - start : end - start;
        auto line = text.substr(start, size);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        if (end == string::npos) break;
        start = end + 1;
    } while (start <= text.size());
    using Segment = std::array<std::size_t, 5>;
    std::vector<Segment> segments;
    for (const auto& token : model["semantic"]) {
        const auto& range = token["range"];
        const auto first = range["start"]["line"].get<std::size_t>();
        const auto last = range["end"]["line"].get<std::size_t>();
        for (auto line = first; line <= last && line < lines.size(); ++line) {
            const auto begin = line == first ? range["start"]["character"].get<std::size_t>() : 0;
            const auto end = line == last ? range["end"]["character"].get<std::size_t>()
                : offset_position(lines[line], lines[line].size())["character"].get<std::size_t>();
            if (end > begin) segments.push_back({line, begin, end - begin, token["type"].get<std::size_t>(), token["modifiers"].get<std::size_t>()});
        }
    }
    std::sort(segments.begin(), segments.end());
    Json data = Json::array();
    std::size_t previous_line = 0, previous_character = 0;
    for (const auto& token : segments) {
        data.push_back(token[0] - previous_line);
        data.push_back(token[0] == previous_line ? token[1] - previous_character : token[1]);
        data.push_back(token[2]); data.push_back(token[3]); data.push_back(token[4]);
        previous_line = token[0]; previous_character = token[1];
    }
    return {{"resultId", result_id}, {"data", data}};
}
bool populated_native_feature(const Json* document, const char* field) {
    if (!document || !document->contains("symbols")) return false;
    for (const auto& symbol : (*document)["symbols"])
        if (symbol.is_object() && symbol.contains(field) && !symbol[field].is_null()) return true;
    return false;
}
}

void refresh_local_project(Session& session, bool context_changed) {
    if (!session.local_provider) return;
    if (context_changed) {
        // Facts selected under an earlier target/profile are not silently rebound.
        session.provider_facts = Json::object();
        session.analyzer_materials = Json::array();
        session.facts = Json::object();
    }
    Json projects = Json::array(), limitations = Json::array();
    std::vector<Path> roots;
    if (!session.root.empty()) roots.push_back(session.root);
    if (session.configuration.contains("workspaceFolders")) {
        for (const auto& folder : session.configuration["workspaceFolders"]) {
            if (roots.size() >= 32) break;
            try {
                if (folder.is_object() && folder.contains("uri") && folder["uri"].is_string()) {
                    const auto root = document_file_path(folder["uri"].get<string>());
                    if (std::find(roots.begin(), roots.end(), root) == roots.end()) roots.push_back(root);
                }
            } catch (const RpcFault&) { limitations.push_back({{"code", "non_file_workspace_folder"}}); }
        }
    }
    for (std::size_t i = 0; i < roots.size() && i < 64; ++i) {
        const auto root = fs::absolute(roots[i]).lexically_normal();
        if (!local_path(root)) { limitations.push_back({{"code", "non_local_workspace"}}); continue; }
        Json project{{"root", u8(root)}, {"uri", document_file_uri(root)}, {"configured", false}};
        std::error_code error;
        if (fs::exists(root / "cx.toml", error)) {
            try {
                auto configuration = project_configuration(root, selected_context(session));
                project["configuration"] = configuration;
                project["configured"] = true;
                const auto members = configuration.value("project", Json::object()).value("members", Json::object());
                if (members.is_object()) {
                    for (auto member = members.begin(); member != members.end() && roots.size() < 64; ++member) {
                        if (!member.value().is_string()) continue;
                        const auto relative = path(member.value().get<string>());
                        const auto candidate = (root / relative).lexically_normal();
                        if (relative.is_absolute() || !local_path(candidate) || !inside(root, candidate)) continue;
                        if (std::find(roots.begin(), roots.end(), candidate) == roots.end()) roots.push_back(candidate);
                    }
                }
            } catch (const std::exception&) {
                project["configurationError"] = {{"code", "project_configuration_unavailable"}, {"path", u8(root / "cx.toml")}};
            }
        }
        project["contexts"] = compile_contexts(root, limitations);
        for (auto context : project_material_contexts(root, limitations)) {
            Json retained = Json::array();
            for (const auto& previous : project.at("contexts"))
                if (previous.value("uri", string{}) != context.value("uri", string{}) || previous.value("target", string{}) != context.value("target", string{}) ||
                    previous.value("configuration", previous.value("profile", string{})) != context.value("configuration", string{})) retained.push_back(previous);
            retained.push_back(std::move(context)); project["contexts"] = std::move(retained);
        }
        projects.push_back(std::move(project));
    }
    session.project_context = {{"format", "cxlsp-project-context/1"}, {"selected", selected_context(session)},
        {"projects", projects}, {"limitations", limitations}, {"compilerExecuted", false},
        {"dependencyResolutionExecuted", false}, {"snapshot", session.snapshot}};
    session.project_context["contexts"] = Json::array();
    for (const auto& project : projects) for (const auto& context : project.at("contexts")) {
        const auto target = context.value("target", string{});
        const auto configuration = context.value("configuration", context.value("profile", string{}));
        if (!target.empty() && !configuration.empty() && (context.contains("arguments") || context.contains("command")))
            session.project_context["contexts"].push_back({{"target", target}, {"configuration", configuration},
                {"source", context.at("uri")}, {"compileContext", context}, {"supported", context.value("supported", true)}});
        if (!target.empty() && !configuration.empty() && context.contains("originalUri") && context.at("originalUri") != context.at("uri"))
            session.project_context["contexts"].push_back({{"target", target}, {"configuration", configuration}, {"source", context.at("originalUri")}, {"compileContext", context}, {"supported", context.value("supported", true)}});
    }
    if (session.project_selection && session.project_selection->synchronize(session, false)) {
        if (session.configuration.contains("cxlsp") && session.configuration.at("cxlsp").is_object()) {
            session.configuration["cxlsp"].erase("target"); session.configuration["cxlsp"].erase("profile");
        }
        session.project_context["selected"] = selected_context(session);
        session.project_context["projectSelection"] = nullptr;
    }
}

void refresh_local_document(Session& session, const string& uri) {
    if (!session.local_provider) return;
    const auto* open = document_entry(session.documents, uri);
    if (!open) return;
    const auto actual_uri = open->value("uri", uri);
    if (const auto* previous = document_entry(session.local_documents, actual_uri);
        previous && previous->contains("text") && (*previous)["text"] != (*open)["text"] && session.provider_facts.contains("documents")) {
        std::vector<string> stale;
        for (const auto& [key, ignored] : session.provider_facts["documents"].items()) {
            (void)ignored;
            if (document_uri_key(key) == document_uri_key(actual_uri)) stale.push_back(key);
        }
        for (const auto& key : stale) session.provider_facts["documents"].erase(key);
    }
    auto local = local_document_facts(actual_uri, *open);
    local["contexts"] = contexts_for_document(session, actual_uri);
    if (session.local_tools.diagnostics) {
        const auto provided = session.local_tools.diagnostics(*open, session.configuration);
        if (!provided.is_array()) throw RpcFault(-32603, "Local diagnostic integration must return Diagnostic[]");
        for (const auto& diagnostic : provided) local["diagnostics"].push_back(diagnostic);
    }
    session.local_documents[actual_uri] = local;
    auto effective = local;
    if (const auto* native = native_document(session, actual_uri, *open)) {
        effective = *native;
        effective["provider"] = session.provider_facts.value("provider", string("provider"));
        effective["uri"] = actual_uri;
        effective["version"] = (*open)["version"];
        for (const char* field : {"symbols", "types", "completions", "imports"})
            if (!effective.contains(field) || effective[field].empty()) effective[field] = local[field];
        if (!effective.contains("diagnostics")) effective["diagnostics"] = Json::array();
        for (const auto& diagnostic : local["diagnostics"]) effective["diagnostics"].push_back(diagnostic);
        effective["contexts"] = local["contexts"];
    }
    effective["diagnosticResultId"] = std::to_string(session.snapshot) + ":" + (*open)["version"].dump();
    if (!session.facts.is_object() || !session.facts.contains("documents"))
        session.facts = {{"format", "cx-editor-facts/1"}, {"provider", "cxlsp"}, {"language", "cpp"}, {"documents", Json::object()}};
    std::vector<string> aliases;
    for (const auto& [key, ignored] : session.facts["documents"].items()) {
        (void)ignored;
        if (key != actual_uri && document_uri_key(key) == document_uri_key(actual_uri)) aliases.push_back(key);
    }
    for (const auto& alias : aliases) session.facts["documents"].erase(alias);
    session.facts["documents"][actual_uri] = std::move(effective);
    if (!native_document(session, actual_uri, *open) && session.facts.contains("sourceMaps")) {
        Json current = Json::array();
        for (const auto& mapping : session.facts["sourceMaps"])
            if (mapping.value("originalUri", string{}).empty() ||
                document_uri_key(mapping["originalUri"].get<string>()) != document_uri_key(actual_uri)) current.push_back(mapping);
        session.facts["sourceMaps"] = std::move(current);
    }
}
void refresh_local_documents(Session& session) {
    if (!session.local_provider) return;
    session.local_documents = Json::object();
    session.facts = session.provider_facts;
    for (const auto& [uri, document] : session.documents.items()) {
        (void)document; refresh_local_document(session, uri);
    }
}

Json cxlsp_capabilities(const Session& session) {
    Json capabilities{
        {"positionEncoding", "utf-16"},
        {"textDocumentSync", {{"openClose", true}, {"change", 2}, {"save", {{"includeText", true}}}}},
        {"workspace", {{"workspaceFolders", {{"supported", true}, {"changeNotifications", true}}}}},
        {"documentSymbolProvider", true}, {"workspaceSymbolProvider", {{"resolveProvider", true}}}, {"hoverProvider", true},
        {"definitionProvider", true}, {"declarationProvider", true},
        {"implementationProvider",true},{"typeDefinitionProvider",true},
        {"renameProvider", {{"prepareProvider", true}}},
        {"documentLinkProvider", {{"resolveProvider", true}}},
        {"codeLensProvider", {{"resolveProvider", true}}}, {"inlayHintProvider", {{"resolveProvider", true}}},
        {"documentHighlightProvider", true}, {"foldingRangeProvider", true}, {"selectionRangeProvider", true},
        {"callHierarchyProvider", true}, {"typeHierarchyProvider", true},
        {"completionProvider", {{"resolveProvider", true}}},
        {"signatureHelpProvider", {{"triggerCharacters", Json::array({"(", ","})}, {"retriggerCharacters", Json::array({","})}}},
        {"diagnosticProvider", {{"identifier", "cxlsp"}, {"interFileDependencies", false}, {"workspaceDiagnostics", true}}},
        {"semanticTokensProvider", {{"legend", {{"tokenTypes", Json::array({"namespace", "type", "class", "enum", "function", "variable", "parameter", "keyword", "string", "number", "comment", "operator"})},
            {"tokenModifiers", Json::array({"declaration", "definition", "readonly"})}}}, {"full", {{"delta", true}}}, {"range", true}}},
        {"experimental", {{"cx", {{"provider", "cxlsp"}, {"sourceModel", true}, {"compilerTypeInference", false},
            {"positionEncodings", Json::array({"utf-16"})}, {"cancellation", "between-requests"},
            {"methods", Json::array({"cx/projectContext", "cx/documentContext", "cx/sourceModel", "cx/selectContext", "cx/updateFacts", "cx/type"})}}}}}
    };
    auto& cx = capabilities["experimental"]["cx"];
    cx["typedFactImport"] = true;
    cx["cppTypeRepresentation"] = "cx.native-type/1";
    cx["pythonTypes"] = {{"inputFormat", "cx-python-type-records/1"}, {"inference", false},
        {"binding", "exact-buffer-version-snapshot"}, {"references", "same-response"}};
    cx["pythonImports"] = {{"searchPaths", "explicit-local-only"}, {"regularPackages", true}, {"namespacePackages", false}, {"execution", false}};
    cx["completion"] = {{"symbols", "explicit-provider-identity"}, {"calls", "provider-parameters"}, {"snippets", "client-capability"},
        {"imports", "literal-header-or-named-module-preamble"}, {"binding", "exact-current-buffer-version-snapshot"}};
    cx["methods"].push_back("cx/updatePythonTypeRecords");
    cx["typedRename"] = {{"identity", "explicit-provider-and-id"}, {"versionsRequired", true}, {"openDocumentsRequired", true}, {"asciiIdentifiers", true}};
    cx["includeGraph"] = {{"resolution", "open-document-candidates"}, {"preprocessingActivity", "unknown"}};
    cx["hierarchies"] = {{"calls", "explicit-symbolId-and-calls"}, {"types", "explicit-type-identity-and-bases"},
        {"currentOpenDocumentsOnly", true}, {"missingFacts", "empty-result"}};
    for (const char* method : {"cx/updateCxcFacts", "cx/includeGraph", "cx/overloadDecisions", "cx/typeAvailability", "cx/typeOccurrences", "cx/typeSnapshot", "cx/typeSnapshot/acquire", "cx/typeSnapshot/get", "cx/typeSnapshot/release"}) cx["methods"].push_back(method);
    cx["typeSnapshot"] = {{"ranges", "exact-current-buffer"}, {"types", "owning-explicit-facts"}, {"staleStatus", "staleSnapshot"}};
    cx["documentLinks"] = {{"explicitFacts", true}, {"fallback", "open-document-include-graph"}, {"targetAccess", "no-fetch"}};
    cx["workspaceSymbolResolve"] = {{"identity", "explicit-provider-and-id"}, {"versionsRequired", true}, {"openDocumentsRequired", true}};
    cx["workspaceDiagnostics"] = {{"scope", "current-open-documents-and-previously-reported-closures"}, {"unopenedAnalysis", false}};
    if (session.local_tools.formatting) {
        capabilities["documentFormattingProvider"] = true;
        capabilities["documentRangeFormattingProvider"] = true;
        capabilities["documentOnTypeFormattingProvider"] = {
            {"firstTriggerCharacter", ";"}, {"moreTriggerCharacter", Json::array({"}"})}};
    }
    capabilities["codeActionProvider"] = true;
    capabilities["workspace"]["fileOperations"] = {
        {"willRename", {{"filters", Json::array({{{"scheme", "file"}, {"pattern", {{"glob", "**/*"}, {"matches", "file"}}}}})}}},
        {"didCreate", {{"filters", Json::array({{{"scheme", "file"}, {"pattern", {{"glob", "**/*"}}}}})}}},
        {"didRename", {{"filters", Json::array({{{"scheme", "file"}, {"pattern", {{"glob", "**/*"}}}}})}}},
        {"didDelete", {{"filters", Json::array({{{"scheme", "file"}, {"pattern", {{"glob", "**/*"}}}}})}}}};
    cx["projectSelection"] = true;
    cx["dependencyChanges"] = true;
    cx["hierarchicalSymbols"] = "exact-provider-ranges";
    cx["importCodeActions"] = "explicit-provider-origins";
    cx["methods"].push_back("cx/selectProjectContext");
    cx["nativeConstraintContext"] = "current-bound-cxc-summary-no-satisfiability";
    cx["nativeModuleFacts"] = {{"explicitReport", true}, {"cxcEmitterAvailable", false}};
    cx["methods"].push_back("cx/nativeConstraints");
    cx["methods"].push_back("cx/nativeModuleFacts");
    cx["analyzer"] = {{"engine", "CxAanalyzer"}, {"enabled", analyzer_enabled(session)}, {"readOnly", true}};
    for (const char* method : {"cx/analyze", "cx/analyzerQuery", "cx/analyzerCapabilities"}) cx["methods"].push_back(method);
    cx["projectFacts"] = {{"load", true}, {"explicitRefresh", true}, {"automaticCompilerExecution", false}, {"requiresRecordedContext", true}};
    for (const char* method : {"cx/loadProjectFacts", "cx/refreshProjectFacts", "cx/nativeTypeGraph","cx/nativeTypeUses","cx/nativeCallableSignature", "cx/nativeTypeDecomposition", "cx/nativeTypeAliasChain", "cx/nativeOverloadSet", "cx/nativeConversion", "cx/nativeToolchainContext", "cx/cpp2TypeOccurrences", "cx/analyzerWorkspaceDiagnostics", "cx/moduleDependencyContext", "cx/cpp2GeneratedLocations"}) cx["methods"].push_back(method);
    if (session.provider_facts.contains("documents")) {
        for (const auto& document : session.provider_facts["documents"])
            if (populated_native_feature(&document, "references")) capabilities["referencesProvider"] = true;
    }
    return capabilities;
}

std::optional<Json> cxlsp_request(Session& session, const string& method, const Json& params) {
    if (method == "cx/loadProjectFacts" || method == "cx/refreshProjectFacts") return project_facts_request(session, method, params);
    if (method == "cx/nativeTypeGraph") return native_type_graph(session, params);
    if (method == "cx/nativeTypeUses") return native_type_uses(session, params);
    if (method == "cx/nativeCallableSignature") return native_callable_signature(session, params);
    if (method == "cx/nativeTypeDecomposition") return native_type_decomposition(session, params);
    if (method == "cx/nativeTypeAliasChain") return native_type_alias_chain(session, params);
    if (method == "cx/nativeOverloadSet") return native_overload_set(session, params);
    if (method == "cx/nativeConversion") return native_conversion_query(session, params);
    if (method == "cx/nativeToolchainContext") return native_toolchain_context_query(params);
    if (method == "cx/cpp2TypeOccurrences") return cpp2_type_occurrences(session, params);
    if (method == "cx/analyzerWorkspaceDiagnostics") return analyzer_workspace_diagnostics(session);
    if (method == "cx/moduleDependencyContext") return editor_module_dependency_context(session, params);
    if (method == "cx/cpp2GeneratedLocations") return cpp2_reverse_map_request(session, params);
    if (method == "cx/analyze" || method == "cx/analyzerQuery" || method == "cx/analyzerCapabilities") return editor_analyzer_request(session, method, params);
    if (session.native_tsp && method == "cx/capabilities") return cxtsp_capabilities(session);
    if (session.native_tsp && method == "cx/typeSnapshot") return cxtsp_snapshot_query(session, params);
    if (session.native_tsp && method == "cx/updatePythonTypeRecords") throw RpcFault(-32601, "Use explicit python-facts compatibility for Python records");
    if (method == "cx/updateCxcFacts" || method == "cx/updatePythonTypeRecords") {
        if (!params.is_object() || !params.contains("report") || !params.contains("documents") ||
            !params.contains("snapshot") || !params["snapshot"].is_number_integer() || params["snapshot"] < 0)
            throw RpcFault(-32602, "Type-fact import requires report, current documents and snapshot");
        if (method == "cx/updatePythonTypeRecords" && (!params["report"].is_object() ||
            params["report"].value("format", string{}) != "cx-python-type-records/1"))
            throw RpcFault(-32602, "Python import requires an explicit cx-python-type-records/1 report");
        if (params.contains("context") && params["context"] != selected_context(session))
            throw RpcFault(-32802, "Compiler facts refer to another selected context");
        Path directory;
        if (params.contains("directory")) {
            if (!params["directory"].is_string()) throw RpcFault(-32602, "Compiler directory must be local absolute text");
            directory = path(params["directory"].get<string>());
            if (!directory.is_absolute() || !local_path(directory)) throw RpcFault(-32602, "Compiler directory must be local and absolute");
        }
        const auto imported = import_tsp_type_facts(session, params["report"], params["documents"], params["snapshot"].get<std::uint64_t>(), directory);
        if (!imported.ok) {
            const auto stale = imported.error.value("code", string{}).starts_with("stale");
            throw RpcFault(stale ? -32802 : -32602, imported.error.value("message", string("Compiler fact import failed")), imported.error);
        }
        return Json{{"accepted", true}, {"snapshot", imported.snapshot}, {"provider", session.provider_facts.value("provider", string{})},
            {"documents", session.provider_facts["documents"].size()}, {"limitations", session.provider_facts.value("limitations", Json::array())}};
    }
    if (method == "cx/includeGraph") return include_graph(session, params);
    if (method == "workspace/diagnostic") return native_workspace_diagnostics(session, params);
    if (method == "completionItem/resolve") return resolve_completion_item(session, params);
    if (method == "cx/typeSnapshot") return native_snapshot_query(session, params);
    if(method=="cx/typeSnapshot/acquire"||method=="cx/typeSnapshot/get"||method=="cx/typeSnapshot/release")
        return snapshot_handle_request(session,method,params);
    if(method=="textDocument/semanticTokens/range")return Json{{"data",semantic_tokens_range(session,params)}};
    if (method == "textDocument/prepareCallHierarchy" || method == "callHierarchy/incomingCalls" || method == "callHierarchy/outgoingCalls")
        return native_call_hierarchy(session, method, params);
    if (method == "textDocument/prepareTypeHierarchy" || method == "typeHierarchy/supertypes" || method == "typeHierarchy/subtypes")
        return lsp_type_hierarchy(session, method, params);
    if (method == "textDocument/documentLink") return native_document_links(session, params);
    if (method == "documentLink/resolve") return resolve_document_link(session, params);
    if (method == "inlayHint/resolve") return resolve_inlay_hint(session, params);
    if (method == "codeLens/resolve") return resolve_code_lens(session, params);
    if (method == "workspace/symbol") return native_workspace_symbols(session, params);
    if (method == "workspace/willRenameFiles") return rename_file_includes(session, params);
    if (method == "workspaceSymbol/resolve") return resolve_workspace_symbol(session, params);
    if (method == "textDocument/codeLens") return code_lenses(session, params);
    if (method == "textDocument/inlayHint") return inlay_hints(session, params);
    if (method == "textDocument/documentHighlight") return typed_document_highlight(session, params);
    if (method == "textDocument/foldingRange") return folding_ranges(session, params);
    if (method == "textDocument/selectionRange") return selection_range_request(session, params);
    if (method == "textDocument/prepareRename" || method == "textDocument/rename"){
        auto result=typed_symbol_rename(session,params,method=="textDocument/prepareRename");
        if(method=="textDocument/rename"&&result.is_object()&&result.contains("documentChanges"))
            return plan_workspace_edit(result,session.documents);
        return result;
    }
    if (method == "cx/overloadDecisions" || method == "cx/typeAvailability") {
        string uri;
        const auto& document = current_editor_document(session, params, uri);
        const auto* provided = current_editor_provider_document(session, uri);
        Json result{{"uri", uri}, {"version", document["version"]}, {"snapshot", session.snapshot}, {"available", provided != nullptr}};
        if (method == "cx/overloadDecisions") {
            Json records = Json::array();
            if (provided) for (const auto& row : session.provider_facts.value("overloads", Json::array()))
                if (document_uri_key(row.value("uri", string{})) == uri) records.push_back(row);
            result["items"] = std::move(records);
        } else {
            for (const char* field : {"computed", "declared", "expected"}) {
                bool available = false;
                if (provided) for (const auto& entry : provided->value("types", Json::array()))
                    if (entry.contains(field) && entry[field].is_object() && entry[field].value("kind", string{}) == "cx.native-type/1") available = true;
                result[field] = available;
            }
            result["limitations"] = session.provider_facts.value("limitations", Json::array());
        }
        return result;
    }
    if (method == "cx/projectContext") return session.project_context;
    if (method == "cx/nativeConstraints") return native_context_query(session, params);
    if (method == "cx/nativeModuleFacts") return native_module_query(session, params);
    if (method == "cx/selectProjectContext") {
        if (!params.is_object()) throw RpcFault(-32602, "Project context selection must be an object");
        if (!session.project_selection) session.project_selection = std::make_shared<ProjectContextSelection>();
        auto request = params;
        if (request.contains("source")) {
            if (!request.at("source").is_string()) throw RpcFault(-32602, "source must be a local file URI or path");
            const auto source = request.at("source").get<string>();
            if (source.find('\0') != string::npos || (source.find("://") != string::npos && !source.starts_with("file:")))
                throw RpcFault(-32602, "source must be local");
            auto file = source.starts_with("file:") ? document_file_path(source) : path(source);
            if (file.is_relative()) file = session.root / file;
            if (!local_path(file)) throw RpcFault(-32602, "source must be local");
            request["source"] = document_uri_key(document_file_uri(file));
        }
        std::optional<std::uint64_t> expected;
        if (params.contains("snapshot")) {
            if (!params.at("snapshot").is_number_integer() || (!params.at("snapshot").is_number_unsigned() && params.at("snapshot").get<std::int64_t>() < 0))
                throw RpcFault(-32602, "snapshot must be nonnegative");
            expected = params.at("snapshot").get<std::uint64_t>();
        }
        const auto choice = session.project_selection->select(session, request, expected);
        Json selected = nullptr;
        if (choice) {
            selected = {{"target", choice->target}, {"configuration", choice->configuration},
                {"source", choice->source}, {"compileContext", choice->compile_context}};
            if (!session.configuration.is_object()) session.configuration = Json::object();
            auto& config = session.configuration["cxlsp"];
            if (!config.is_object()) config = Json::object();
            config["target"] = choice->target; config["profile"] = choice->configuration;
        } else if (session.configuration.contains("cxlsp") && session.configuration.at("cxlsp").is_object()) {
            session.configuration["cxlsp"].erase("target"); session.configuration["cxlsp"].erase("profile");
        }
        session.project_context["projectSelection"] = selected;
        session.project_context["selected"] = selected_context(session);
        session.project_context["snapshot"] = session.snapshot;
        refresh_local_documents(session);
        return Json{{"selected", choice.has_value()}, {"context", selected}, {"snapshot", session.snapshot},
            {"reason", choice ? "selected-explicit-compile-context" : "no-unambiguous-supported-context"}};
    }
    if (method == "workspace/didCreateFiles" || method == "workspace/didRenameFiles" || method == "workspace/didDeleteFiles") {
        const auto changed = editor_file_operations(session, method, params);
        if (changed.at("changed").get<bool>()) { refresh_local_project(session, true); refresh_local_documents(session); }
        return Json(nullptr);
    }
    if (method == "workspace/didChangeWatchedFiles") {
        if (!params.is_object() || !params.contains("changes") || !params["changes"].is_array())
            throw RpcFault(-32602, "Watched-file changes must be an array");
        const auto changed = editor_dependency_changes(session, params.at("changes"));
        if (changed.at("changed").get<bool>()) { refresh_local_project(session, true); refresh_local_documents(session); }
        return Json(nullptr);
    }
    if (method == "cx/selectContext") {
        if (!params.is_object()) throw RpcFault(-32602, "Context selection must be an object");
        auto selected = session.configuration.value("cxlsp", Json::object());
        if (!selected.is_object()) selected = Json::object();
        for (const char* field : {"target", "profile"}) {
            if (!params.contains(field)) continue;
            if (!params[field].is_string()) throw RpcFault(-32602, string(field) + " must be a string");
            selected[field] = params[field];
        }
        session.configuration["cxlsp"] = std::move(selected);
        session.semantic_tokens.clear();
        ++session.snapshot; refresh_local_project(session, true); refresh_local_documents(session);
        return session.project_context;
    }
    if (method == "cx/updateFacts") {
        if (!params.is_object() || !params.contains("facts")) throw RpcFault(-32602, "cx/updateFacts requires facts");
        if (params.contains("context") && params["context"] != selected_context(session))
            throw RpcFault(-32802, "Provider facts refer to another selected context");
        auto incoming = normalize_facts(params["facts"]);
        if (session.native_tsp) {
            if (incoming.value("language", string{}) == "python") throw RpcFault(-32602, "CXTSP accepts native C++/Cpp2 facts");
            for (const auto& document : incoming.at("documents")) if (document.value("language", string{}) == "python")
                throw RpcFault(-32602, "Use explicit Python compatibility for Python document facts");
        }
        if (incoming.contains("snapshot") && incoming["snapshot"] != session.snapshot)
            throw RpcFault(-32802, "Provider facts refer to another workspace snapshot");
        for (const auto& document : incoming.at("documents"))
            if (document.contains("snapshot") && document.at("snapshot") != session.snapshot)
                throw RpcFault(-32802, "Provider document refers to another workspace snapshot");
        const auto prior_snapshot = session.snapshot;
        ++session.snapshot;
        incoming["snapshot"] = session.snapshot;
        for (const char* field : {"nativeFacts", "nativeModuleReport"}) if (incoming.contains(field)) {
            auto& nested = incoming[field];
            if (nested.contains("snapshot") && nested.at("snapshot") == prior_snapshot) {
                nested["snapshot"] = session.snapshot;
                if (nested.contains("records") && nested.at("records").is_array())
                    for (auto& record : nested["records"]) if (record.is_object() && record.contains("snapshot") && record.at("snapshot") == prior_snapshot)
                        record["snapshot"] = session.snapshot;
            }
        }
        if(incoming.contains("implementationNavigation"))incoming["implementationNavigation"]["snapshot"]=session.snapshot;
        for (auto& document : incoming.at("documents")) document["snapshot"] = session.snapshot;
        session.provider_facts = std::move(incoming);
        session.analyzer_materials = Json::array();
        refresh_local_documents(session);
        return Json{{"accepted", true}, {"provider", session.provider_facts["provider"]}, {"snapshot", session.snapshot}};
    }
    if(method=="textDocument/implementation" || method=="textDocument/typeDefinition")
        return lsp_implementation_targets(session,method,params);
    if (method == "textDocument/documentSymbol") {
        string uri;
        current_editor_document(session, params, uri);
        const auto* native = current_editor_provider_document(session, uri);
        if (native && native->contains("symbols") && native->at("symbols").is_array())
            for (const auto& symbol : native->at("symbols"))
                if (symbol.is_object() && symbol.contains("id") && symbol.contains("selectionRange"))
                    return native_document_symbols(session, params);
        return std::nullopt;
    }
    const bool local_method = method == "cx/documentContext" || method == "cx/sourceModel" ||
        method == "textDocument/semanticTokens/full" || method == "textDocument/semanticTokens/full/delta" || method == "textDocument/hover" ||
        method == "textDocument/definition" || method == "textDocument/declaration" ||
        method == "textDocument/completion" || method == "textDocument/signatureHelp" || method == "textDocument/diagnostic" ||
        method == "textDocument/formatting" || method == "textDocument/rangeFormatting" ||
        method == "textDocument/onTypeFormatting" || method == "textDocument/codeAction";
    if (!local_method) return std::nullopt;
    string uri;
    const auto& document = open_document(session, params, uri);
    if(method=="textDocument/completion"&&params.contains("position")&&uri.ends_with("/cx.toml")){
        const auto& text=document.at("text").get_ref<const string&>();
        return Json{{"isIncomplete",false},{"items",regex_pattern_completions(text,params.at("position"))}};
    }
    if(method=="textDocument/definition"&&params.contains("position")&&uri.ends_with("/cx.toml")){
        const auto location=regex_pattern_location(uri,document.at("text").get_ref<const string&>(),params.at("position"));
        return location?Json::array({*location}):Json::array();
    }
    const auto* model = document_entry(session.local_documents, uri);
    if (!model) throw RpcFault(-32802, "Local document model is unavailable");
    if (method == "cx/documentContext")
        return Json{{"uri", uri}, {"version", document["version"]}, {"contexts", contexts_for_document(session, uri)},
            {"selected", selected_context(session)}, {"providerFactsCurrent", native_document(session, uri, document) != nullptr},
            {"compilerExecuted", false}, {"snapshot", session.snapshot}};
    if (method == "cx/sourceModel") {
        Json result{{"uri", uri}, {"version", document["version"]}, {"provider", "cxlsp-source"}, {"compilerSemantics", false}};
        for (const char* field : {"declarations", "types", "imports", "truncated"}) result[field] = (*model)[field];
        return result;
    }
    const auto result_id = std::to_string(session.snapshot) + ":" + document["version"].dump();
    if (method == "textDocument/semanticTokens/full" || method == "textDocument/semanticTokens/full/delta") {
        const auto tokens = semantic_tokens(*model, result_id);
        const auto version = document.at("version").get<std::int64_t>();
        if (method == "textDocument/semanticTokens/full")
            return session.semantic_tokens.full(uri, version, session.snapshot, tokens.at("data"));
        if (!params.contains("previousResultId") || !params["previousResultId"].is_string())
            throw RpcFault(-32602, "Semantic tokens delta requires previousResultId");
        return session.semantic_tokens.delta(uri, version, session.snapshot, params["previousResultId"].get<string>(), tokens.at("data"));
    }
    if (method == "textDocument/diagnostic") {
        if (params.value("previousResultId", string{}) == result_id)
            return Json{{"kind", "unchanged"}, {"resultId", result_id}};
        const auto notifications = diagnostic_notifications(session, uri);
        return Json{{"kind", "full"}, {"resultId", result_id}, {"items", notifications.empty() ? Json::array() : notifications[0]["params"]["diagnostics"]}};
    }
    if (method == "textDocument/formatting" || method == "textDocument/rangeFormatting" ||
        method == "textDocument/onTypeFormatting") {
        if (!session.local_tools.formatting) return std::nullopt;
        auto current = document;
        current["editorConfiguration"] = session.configuration;
        auto request = params;
        if (method == "textDocument/onTypeFormatting") {
            if (!params.contains("position") || !params.contains("ch") || !params.at("ch").is_string())
                throw RpcFault(-32602, "On-type formatting requires a position and trigger character");
            const auto& trigger = params.at("ch").get_ref<const string&>();
            const auto& text = document.at("text").get_ref<const string&>();
            const auto end = position_offset(text, params.at("position"));
            if ((trigger != ";" && trigger != "}") || end == 0 || text[end - 1] != trigger.front())
                return Json::array();
            const auto previous = text.rfind('\n', end - 1);
            const auto begin = previous == string::npos ? 0 : previous + 1;
            request["range"] = {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
        }
        auto edits = session.local_tools.formatting(current, request, method != "textDocument/formatting");
        if (!edits.is_array()) throw RpcFault(-32603, "Formatting integration must return TextEdit[]");
        return edits;
    }
    if (method == "textDocument/codeAction") {
        auto actions = editor_import_code_actions(session, params);
        if (!session.local_tools.code_actions) {
            if(editor_lint_enabled(session.configuration)) {
                const auto& source=document.at("text").get_ref<const string&>();
                const auto findings=lint::analyze(source,editor_lint_selection(session.configuration),true);
                auto request=params;
                if(request.contains("textDocument") && request.at("textDocument").is_object())
                    request["textDocument"]["uri"]=uri;
                const auto fixes=editor_lint_fix_actions(uri,document,session.configuration,findings,request);
                for(const auto& fix:fixes)actions.push_back(fix);
            }
            return actions;
        }
        auto current = document;
        current["editorConfiguration"] = session.configuration;
        const auto tool_actions = session.local_tools.code_actions(current, params);
        if (!tool_actions.is_array()) throw RpcFault(-32603, "Code action integration must return CodeAction[]");
        for (const auto& action : tool_actions) actions.push_back(action);
        return actions;
    }
    if (!params.contains("position")) throw RpcFault(-32602, "CXLSP requires a position");
    const auto& text = document["text"].get_ref<const string&>();
    const auto offset = position_offset(text, params["position"]);
    const auto* native = native_document(session, uri, document);
    if(method=="textDocument/hover" && current_editor_provider_document(session,uri)){
        auto typed=type_fact_hover(session.provider_facts,uri,params["position"]);
        if(!typed.is_null())return typed;
    }
    if (method == "textDocument/hover" && current_editor_provider_document(session, uri)) {
        for (const auto& entry : native->value("types", Json::array())) {
            if (!entry.contains("range") || !entry.contains("computed") || !entry["computed"].is_object() ||
                entry["computed"].value("kind", string{}) != "cx.native-type/1") continue;
            const auto first = position_offset(text, entry["range"]["start"]), last = position_offset(text, entry["range"]["end"]);
            if (first == last ? offset != first : offset < first || offset >= last) continue;
            auto label = entry["computed"].value("provider", string("provider")) + " type: " + entry["computed"].value("spelling", string{});
            if (entry.contains("expected") && entry["expected"].is_object()) label += "\nExpected: " + entry["expected"].value("spelling", string{});
            label += "\nExplicit compiler observation: " + entry["computed"].value("origin", string{});
            return Json{{"contents", {{"kind", "plaintext"}, {"value", label}}}, {"range", entry["range"]}};
        }
    }
    const auto field = method == "textDocument/hover" ? "hover" : method == "textDocument/definition" ? "definition" :
        method == "textDocument/declaration" ? "declaration" : method == "textDocument/signatureHelp" ? "signature" : "completion";
    if (method != "textDocument/completion" && populated_native_feature(native, field)) {
        auto supplied = lsp_features(session, method, params);
        if (!supplied.is_null() && !supplied.empty()) return supplied;
    }
    if (method == "textDocument/signatureHelp") {
        const Json* selected = nullptr;
        for (const auto& call : (*model)["calls"])
            if (call["begin"].get<std::size_t>() <= offset && offset <= call["end"].get<std::size_t>() &&
                (!selected || call["begin"].get<std::size_t>() > (*selected)["begin"].get<std::size_t>())) selected = &call;
        if (!selected) return Json(nullptr);
        const auto& declaration = (*model)["declarations"][(*selected)["symbol"].get<std::size_t>()];
        std::size_t parameter = 0;
        for (const auto& comma : (*selected)["commas"]) if (comma.get<std::size_t>() < offset) ++parameter;
        if(const auto* facts=current_editor_provider_document(session,uri); facts&&selected->contains("callee")){
            auto typed=signature_from_facts(*facts,text,(*selected)["callee"].get<std::size_t>(),
                                            declaration["name"].get<string>(),parameter);
            if(!typed.is_null())return typed;
        }
        if (!declaration.contains("signature")) return Json(nullptr);
        auto signature = declaration["signature"];
        const auto count = signature["signatures"][0]["parameters"].size();
        if (count) signature["activeParameter"] = std::min(parameter, count - 1);
        return signature;
    }
    if (method == "textDocument/completion") {
        auto begin = offset;
        while (begin && (static_cast<unsigned char>(text[begin - 1]) >= 0x80 || std::isalnum(static_cast<unsigned char>(text[begin - 1])) || text[begin - 1] == '_')) --begin;
        const auto prefix = text.substr(begin, offset - begin);
        const auto semantic = provider_symbol_completions(session, params, *model);
        Json items = Json::array(); std::set<string> seen, enhanced, enhanced_documents;
        bool incomplete = semantic.value("isIncomplete", false);
        for (const auto& item : semantic.at("items")) {
            items.push_back(item); seen.insert(item.at("label").get<string>());
            enhanced.insert(item.at("data").at("identity").dump());
            if (item.at("data").at("completionSource") != "workspace")
                enhanced_documents.insert(Json::array({item.at("label"), item.value("detail", Json{})}).dump());
        }
        if (populated_native_feature(native, "completion") ||
            (native && native->contains("completions") && !native->at("completions").empty())) {
            const auto supplied = lsp_features(session, method, params);
            incomplete = incomplete || supplied.value("isIncomplete", false);
            for (const auto& item : supplied.value("items", Json::array())) {
                if (structured_completion_item(item)) continue;
                if (item.contains("identity") && enhanced.contains(item.at("identity").dump())) continue;
                if (item.contains("symbolId") && enhanced.contains(Json{{"provider", session.provider_facts.value("provider", string{})}, {"id", item.at("symbolId")}}.dump())) continue;
                if (enhanced_documents.contains(Json::array({item.at("label"), item.value("detail", Json{})}).dump())) continue;
                if (items.size() >= 256) { incomplete = true; break; }
                auto retained = item;
                if (retained.value("insertTextFormat", Json(1)) == 2 && !completion_snippet_support(session)) {
                    const auto plain = retained.value("plainText", retained.at("label").get<string>());
                    if (plain.find("${") != string::npos || plain.size() > 16384) continue;
                    retained["insertTextFormat"] = 1; retained["insertText"] = plain;
                    if (retained.contains("textEdit") && retained.at("textEdit").is_object() && retained.at("textEdit").contains("newText"))
                        retained["textEdit"]["newText"] = plain;
                }
                items.push_back(std::move(retained)); if (item.contains("label") && item["label"].is_string()) seen.insert(item["label"].get<string>());
            }
        }
        for (const auto& declaration : (*model)["declarations"]) {
            const auto name = declaration["name"].get<string>();
            if (!name.starts_with(prefix) || seen.contains(name) || declaration["offset"].get<std::size_t>() > offset) continue;
            const auto scope = declaration["scope"].get<std::size_t>();
            const auto& lexical_scope = (*model)["scopes"][scope];
            if (offset < lexical_scope["begin"].get<std::size_t>() || offset > lexical_scope["end"].get<std::size_t>()) continue;
            if (items.size() >= 256) break;
            items.push_back({{"label", name}, {"kind", declaration["kind"] == 12 ? 3 : 6}, {"detail", declaration["detail"]},
                {"textEdit", {{"range", {{"start", offset_position(text, begin)}, {"end", params["position"]}}}, {"newText", name}}},
                {"data", {{"provider", "cxlsp-source"}, {"version", document["version"]}}}});
            seen.insert(name);
        }
        defer_completion_metadata(session, items);
        return Json{{"isIncomplete", incomplete || model->value("truncated", false) || items.size() >= 256}, {"items", std::move(items)}};
    }
    const auto* occurrence = occurrence_at(*model, offset);
    if (!occurrence) return method == "textDocument/hover" ? Json(nullptr) : Json::array();
    const auto& declaration = (*model)["declarations"][(*occurrence)["symbol"].get<std::size_t>()];
    if (method == "textDocument/hover")
        return Json{{"contents", {{"kind", "plaintext"}, {"value", declaration["detail"].get<string>() +
            "\n\nCXLSP local source declaration. Compiler type inference has not been performed."}}}, {"range", (*occurrence)["range"]}};
    return Json::array({declaration[method == "textDocument/definition" ? "definition" : "declaration"]});
}

int serve_session(Session& session, std::istream& input, std::ostream& output) {
#ifdef _WIN32
    if (&input == &std::cin && &output == &std::cout &&
        (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1))
        throw RpcFault(-32603, "Cannot select binary protocol stdio");
#endif
    while (!session.exit) {
        std::optional<Json> message;
        try { message = read_message(input); }
        catch (const RpcFault& fault) {
            if (fault.code != -32700) { cerr << "protocol framing failed\n"; return 2; }
            write_message(output, {{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", fault.code}, {"message", string(fault.what())}}}});
            continue;
        } catch (const std::exception&) { cerr << "protocol framing failed\n"; return 2; }
        if (!message) return session.shutdown ? 0 : 1;
        const auto method=message->is_object()&&message->contains("method")&&(*message)["method"].is_string()
            ? (*message)["method"].get<string>() : string("invalid");
        const std::array fields{logging::Field{"method",method},logging::Field{"snapshot",session.snapshot}};
        logging_config::tool_event(logging::Level::debug,session.local_provider?"cxlsp.protocol":"cx.tsp.protocol",
                                   "request received",fields);
        for (auto& response : lsp_message(session, *message)) {
            if(response.is_object()&&response.contains("error"))
                logging_config::tool_event(logging::Level::warn,session.local_provider?"cxlsp.protocol":"cx.tsp.protocol",
                                           "request returned an error",fields);
            if (!session.local_provider && response.is_object() && response.value("result", Json()).is_object() && response["result"].contains("capabilities"))
                response["result"]["capabilities"] = negotiated_capabilities(session);
            write_message(output, response);
        }
    }
    return session.shutdown ? 0 : 1;
}

int cxlsp(const Options& options) { return cxlsp(options, native_tools()); }
int cxlsp(const Options& options, LspTools tools) {
    Session session;
    session.local_provider = true;
    session.local_tools = std::move(tools);
    session.root = options.protocol_directory.empty() ? fs::current_path() : fs::absolute(path(options.protocol_directory));
    if (!local_path(session.root)) throw RpcFault(-32602, "CXLSP serves local workspaces only");
    session.configuration["cxlsp"] = {{"target", options.target}, {"profile", options.profile.empty() ? options.release ? "release" : "debug" : options.profile}};
    if (!options.protocol_facts.empty()) {
        auto file = path(options.protocol_facts);
        if (file.is_relative()) file = session.root / file;
        session.provider_facts = normalize_facts(read_local_json(file.lexically_normal()));
        session.facts = session.provider_facts;
        session.snapshot = session.provider_facts.value("snapshot", std::uint64_t{0});
    }
    return serve_editor_transport(session, options);
}
} // namespace cx::editor
