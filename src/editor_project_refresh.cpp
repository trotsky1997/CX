// SPDX-License-Identifier: Apache-2.0
#include "editor_project_refresh.hpp"
#include "editor_current.hpp"
#include "editor_tsp_import.hpp"
#include "editor_project_context_selection.hpp"
#include "editor_cpp2_reverse_map.hpp"
#include "analyzer_project.hpp"
#include "cpp2_compile_material.hpp"
#include "analyzer_compiler.hpp"
#include "build_state.hpp"
#include <algorithm>
namespace cx::editor {
namespace {
Path absolute(const Path& file, const Path& directory) { return (file.is_absolute() ? file : directory / file).lexically_normal(); }
Path compiled_source(const Json& unit, const Path& root) {
    return absolute(path(unit.value("compilerSource", unit.value("generatedSource", unit.value("source", string{})))), absolute(path(unit.value("directory", u8(root))), root));
}
Json input_paths(const Json& materials) {
    Json paths = Json::array(); if (!materials.is_array()) return paths;
    for (const auto& material : materials) if (material.is_object() && material.contains("path") && material.at("path").is_string()) paths.push_back(material.at("path"));
    return paths;
}
bool same_uri(const string& a, const string& b) { return document_uri_key(a) == document_uri_key(b); }
} // namespace
Json project_fact_bindings(const Session& session, const string& generated_uri, const string& original_uri) {
    Json bindings = Json::object(); std::size_t bytes = 0;
    for (const auto& [uri, document] : session.documents.items()) {
        if (!document.is_object() || !document.contains("text") || !document.at("text").is_string() || !document.contains("version")) continue;
        const auto file = document_file_path(uri);
        // Generated C++ positions are not interpreted as CPP2 columns. Original
        // CPP2 types still require explicit current exact source-map material.
        if (file.extension() == ".cpp2" || file.extension() == ".h2" || document.value("languageId", string{}) == "cpp2") continue;
        if (!inside(session.root, file) || !fs::is_regular_file(file)) continue;
        const auto& text = document.at("text").get_ref<const string&>();
        if (text.size() > 16u * 1024u * 1024u - bytes || fs::file_size(file) != text.size() || read(file) != text)
            throw RpcFault(-32802, "Save current project buffers before a disk-based CXC refresh, or import explicitly bound external facts");
        bytes += text.size(); bindings[uri] = document;
    }
    // Include only the selected original Cpp2 document for exact map
    // projection, and only alongside its bound physical generated input.
    // Never interpret its text as C++ or prevent a physical report because
    // an unrelated or unsaved original Cpp2 buffer is open.
    if (!original_uri.empty() && !same_uri(original_uri, generated_uri) &&
        editor_document(bindings, generated_uri)) {
        for (const auto& [uri, document] : session.documents.items()) {
            if (!same_uri(uri, original_uri) || !document.is_object() ||
                !document.contains("text") || !document.at("text").is_string() ||
                !document.contains("version") || !document.at("version").is_number_integer()) continue;
            const auto file = document_file_path(uri);
            if ((file.extension() != ".cpp2" && file.extension() != ".h2") ||
                !inside(session.root, file) || !fs::is_regular_file(file)) continue;
            const auto& text = document.at("text").get_ref<const string&>();
            if (text.size() > 16u * 1024u * 1024u - bytes ||
                fs::file_size(file) != text.size() || read(file) != text) continue;
            bytes += text.size();
            bindings[uri] = document;
        }
    }
    return bindings;
}
namespace {
void require_bindings_unchanged(const Session& session, const Json& bindings) {
    for (const auto& [uri, binding] : bindings.items()) {
        const auto* current = editor_document(session.documents, uri); const auto file = document_file_path(uri);
        if (!current || current->at("version") != binding.at("version") || current->at("text") != binding.at("text") || !fs::is_regular_file(file) ||
            fs::file_size(file) != binding.at("text").get_ref<const string&>().size() || read(file) != binding.at("text").get_ref<const string&>())
            throw RpcFault(-32802, "Project source bindings changed while CXC material was collected");
    }
}
}
Json project_material_contexts(const Path& root, Json& limitations) {
    Json contexts = Json::array(); const auto file = artifact_root(root) / "compile_facts.json";
    if (!fs::is_regular_file(file)) return contexts;
    try {
        const auto collection = read_analyzer_material(file);
        if (!collection.is_object() || collection.value("format", string{}) != "cx-compile-facts/1" || !collection.contains("context") || !collection.at("context").is_object() || !collection.contains("units") || !collection.at("units").is_array()) {
            limitations.push_back({{"code", "project_material_unstamped"}, {"path", u8(file)}}); return contexts;
        }
        const auto& stamp = collection.at("context");
        const auto target = stamp.value("target", string{}), profile = stamp.value("profile", string{});
        if (target.empty() || profile.empty()) { limitations.push_back({{"code", "project_material_context_missing"}, {"path", u8(file)}}); return contexts; }
        const auto changes = stamp.contains("inputMaterials") ? analyzer_input_changes(root, stamp.at("inputMaterials")) : Json::array({{{"reason", "project-input-bindings-not-recorded"}}});
        for (std::size_t index = 0; index < collection.at("units").size() && contexts.size() < 4096; ++index) {
            const auto& unit = collection.at("units").at(index);
            if (!unit.is_object() || !unit.contains("arguments") || !unit.at("arguments").is_array() || unit.at("arguments").empty()) continue;
            const auto source = compiled_source(unit, root); if (!inside(root, source)) continue;
            auto directory = absolute(path(unit.value("directory", u8(root))), root);
            Json context{{"uri", document_file_uri(source)}, {"directory", u8(directory)}, {"arguments", unit.at("arguments")}, {"compilerSource", u8(source)},
                {"target", target}, {"profile", profile}, {"configuration", profile}, {"projectPackage", stamp.value("package", string{})},
                {"origin", "existing-CX-compile-facts"}, {"database", u8(file)}, {"materialFile", u8(file)}, {"materialUnit", index},
                {"supported", changes.empty()}, {"inputChanges", changes}, {"executed", false}, {"status", "resolved"},
                {"dependencies", input_paths(stamp.value("inputMaterials", Json::array()))}, {"modules", Json::array()}, {"headers", Json::array()}, {"sources", Json::array()}};
            context["dependencies"].push_back(u8(file));
            for (const auto& input : input_paths(unit.value("inputMaterials", Json::array()))) {
                context["dependencies"].push_back(input);
                const auto extension = u8(path(input.get<string>()).extension());
                if (extension == ".h" || extension == ".hpp" || extension == ".hxx" || extension == ".hh" || extension == ".inc" || extension == ".inl")
                    context["headers"].push_back({{"path", input}, {"origin", "compiler-observed-source-file"}, {"relation", "input-material-not-inferred-import"}});
            }
            context["sources"].push_back({{"uri", document_file_uri(source)}, {"role", "actual-compiler-input"}});
            if (unit.value("language", string{}) == "cpp2" && unit.contains("source") && unit.at("source").is_string()) {
                const auto original = absolute(path(unit.at("source").get<string>()), directory);
                context["originalSource"] = u8(original); context["originalUri"] = document_file_uri(original); context["generatedSource"] = u8(source);
                context["sources"].push_back({{"uri", document_file_uri(original)}, {"role", "original-Cpp2-input"}});
            }
            if (unit.contains("imports") && unit.at("imports").is_array()) for (const auto& imported : unit.at("imports")) {
                if (imported.is_object()) context["modules"].push_back(imported);
                else if (imported.is_string()) context["modules"].push_back({{"name", imported}, {"origin", "existing-CX-build-graph"}, {"resolution", "not-recorded"}});
            }
            for (const char* field : {"module", "interface", "partition", "owner", "sourceMap", "generatedInputs", "inputs", "materials"}) if (unit.contains(field)) context[field] = unit.at(field);
            context["limitations"] = Json::array({{{"code", "module_ast_unavailable"}, {"message", "Dependency records describe actual CX build inputs, not a CXC named-module AST"}}});
            contexts.push_back(std::move(context));
        }
    } catch (const std::exception& error) { limitations.push_back({{"code", "project_material_unavailable"}, {"path", u8(file)}, {"message", error.what()}}); }
    return contexts;
}
Json project_facts_request(Session& session, const string& method, const Json& params) {
    if (!params.is_object()) throw RpcFault(-32602, "Project fact request must be an object");
    if (!params.contains("snapshot") || params.at("snapshot") != session.snapshot) throw RpcFault(-32802, "Project fact request requires the current workspace snapshot");
    string uri; const auto& requested = current_editor_document(session, params, uri);
    const bool refresh = method == "cx/refreshProjectFacts";
    if (!refresh && method != "cx/loadProjectFacts") throw RpcFault(-32601, "Unknown project fact operation");
    const auto snapshot = session.snapshot;
    const auto requested_file = document_file_path(uri);
    const bool requested_cpp2 = requested_file.extension() == ".cpp2" || requested.value("languageId", string{}) == "cpp2";
    const auto require_cpp2_current = [&] {
        if (requested_cpp2 && (!inside(session.root, requested_file) || !fs::is_regular_file(requested_file) || fs::file_size(requested_file) != requested.at("text").get_ref<const string&>().size() || read(requested_file) != requested.at("text").get_ref<const string&>()))
            throw RpcFault(-32802, "Save the current Cpp2 source and regenerate its normal C++ material before project refresh");
    };
    require_cpp2_current();
    Json candidates = Json::array();
    const auto selected = session.project_selection ? session.project_selection->current(session) : std::optional<SelectedProjectContext>{};
    const auto translation = params.value("translationUnit", string{});
    const auto wanted_uri = translation.empty() ? uri : translation.starts_with("file:") ? document_uri_key(translation) : document_file_uri(absolute(path(translation), session.root));
    const auto configuration = session.configuration.value("cxlsp", Json::object());
    for (const auto& project : session.project_context.value("projects", Json::array())) for (const auto& context : project.value("contexts", Json::array())) {
        if (!context.is_object() || context.value("origin", string{}) != "existing-CX-compile-facts") continue;
        if (!same_uri(context.value("uri", string{}), wanted_uri) && !same_uri(context.value("originalUri", string{}), wanted_uri)) continue;
        if (selected && context != selected->compile_context) continue;
        bool active = true;
        for (const auto& [key, field] : {std::pair{"target", "target"}, std::pair{"profile", "profile"}})
            if (configuration.contains(key) && configuration.at(key).is_string() && !configuration.at(key).get_ref<const string&>().empty() && Json(context.value(field, string{})) != configuration.at(key)) active = false;
        if (active && std::find(candidates.begin(), candidates.end(), context) == candidates.end()) candidates.push_back(context);
    }
    if (candidates.size() != 1) return {{"status", "unavailable"}, {"snapshot", snapshot}, {"compilerExecuted", false},
        {"reason", candidates.empty() ? "No recorded current CX compile context for this source; select a translation unit and run an analyzer-enabled check" : "Select one actual project/translation-unit context"}};
    const auto context = candidates.at(0);
    const auto collection = read_analyzer_material(path(context.at("materialFile").get<string>()));
    if (!collection.contains("context") || !collection.at("context").is_object()) throw RpcFault(-32802, "Recorded project context is unavailable");
    const auto& stamp = collection.at("context");
    if (Json(stamp.value("target", string{})) != context.at("target") || Json(stamp.value("profile", string{})) != context.at("profile")) throw RpcFault(-32802, "Recorded target/profile changed");
    if (stamp.contains("inputMaterials") && !analyzer_input_changes(session.root, stamp.at("inputMaterials")).empty()) throw RpcFault(-32802, "Project configuration/dependency inputs changed; regenerate the actual compile context");
    const auto index = context.at("materialUnit").get<std::size_t>();
    if (!collection.contains("units") || !collection.at("units").is_array() || index >= collection.at("units").size()) throw RpcFault(-32802, "Recorded translation unit changed");
    auto unit = collection.at("units").at(index);
    if (unit.at("arguments") != context.at("arguments") || Json(document_file_uri(compiled_source(unit, session.root))) != context.at("uri")) throw RpcFault(-32802, "Recorded source/argument context changed");
    Project project(session.root, false);
    const auto recorded_alias = context.value("projectPackage", string{});
    const auto alias = recorded_alias.empty() ? project.current : recorded_alias;
    if (!project.dirs.contains(alias)) throw RpcFault(-32602, "Recorded package is not in this explicit local project");
    const auto package = project.package(alias, machine(context.at("target").get<string>()), 0, "");
    auto policy = analyzer_project_config(package);
    if (refresh && (!policy.enabled || !policy.semantic)) return {{"status", "disabled"}, {"snapshot", snapshot}, {"compilerExecuted", false}, {"reason", "Enable [analyzer].enabled and semantic in the selected project"}};
    auto bindings = project_fact_bindings(session, context.at("uri").get<string>(), context.value("originalUri", string{}));
    if (bindings.empty()) return {{"status", "unavailable"}, {"snapshot", snapshot}, {"compilerExecuted", false},
        {"reason", "No current physical C++ buffer is bound; original Cpp2 requires an explicit exact mapping and its generated C++ buffer"}};
    Json semantic;
    if (refresh) {
        if (unit.value("language", string{}) == "cpp2" && unit.contains("inputMaterials")) for (const auto& input : unit.at("inputMaterials"))
            if (input.is_object() && input.value("role", string{}) == "original-Cpp2-input" && !analyzer_input_changes(session.root, Json::array({input})).empty())
                throw RpcFault(-32802, "Cpp2 source changed; regenerate its real C++ input before semantic refresh");
        auto arguments = context.at("arguments").get<Strings>(); auto executable = path(arguments.front()); arguments.erase(arguments.begin());
        if (!policy.compiler.empty()) executable = absolute(path(policy.compiler), project.dirs.at(alias));
        semantic = collect_analyzer_semantics(analyzer_semantic_invocation(executable, arguments, path(context.at("directory").get<string>()), compiled_source(unit, session.root), policy.compile_device));
        if (semantic.at("status") != "collected") return {{"status", semantic.at("status")}, {"snapshot", snapshot}, {"material", semantic}, {"compilerExecuted", semantic.at("compilerExecuted")}};
        auto observed = analyzer_observed_inputs(session.root, semantic.at("report"), path(context.at("directory").get<string>()));
        unit["inputMaterials"] = refreshed_cpp2_compile_materials(session.root, unit, semantic.at("sourceText"), std::move(observed));
        unit["status"] = "collected"; unit["report"] = semantic.at("report"); unit["sourceText"] = semantic.at("sourceText"); unit["semantic"] = semantic;
    } else {
        if (unit.contains("inputMaterials") && !analyzer_input_changes(session.root, unit.at("inputMaterials")).empty()) throw RpcFault(-32802, "Recorded compiler input content changed");
        const auto source = compiled_source(unit, session.root);
        if (!unit.contains("sourceText") || !fs::is_regular_file(source) || fs::file_size(source) > 16u * 1024u * 1024u || read(source) != unit.at("sourceText").get_ref<const string&>()) throw RpcFault(-32802, "Recorded translation-unit text is stale");
    }
    require_bindings_unchanged(session, bindings);
    require_cpp2_current();
    Json current_maps = Json::array();
    // Cpp2 refresh must use only newly revalidated historical artifacts.
    // A previous editor map may otherwise bypass the artifact-byte check.
    if (!(refresh && unit.value("language", string{}) == "cpp2") &&
        session.provider_facts.contains("sourceMaps") && session.provider_facts.at("sourceMaps").is_array()) for (const auto& map : session.provider_facts.at("sourceMaps")) {
        if (!map.is_object() || !map.contains("originalUri") || !map.at("originalUri").is_string() || !map.contains("generatedUri") || !map.at("generatedUri").is_string() || !map.contains("originalRange")) continue;
        if (!same_uri(map.at("generatedUri").get<string>(), context.at("uri").get<string>())) continue;
        const auto reverse = cpp2_reverse_map(session, map.at("originalUri").get<string>(), map.at("originalRange"), snapshot);
        if (reverse.status == Cpp2ReverseMapStatus::current) current_maps.push_back(map);
    }
    Json material{{"format", "cx-compile-facts/1"}, {"context", stamp}, {"units", Json::array({unit})}};
    const auto imported = import_tsp_type_facts(session, material, bindings, snapshot, session.root);
    if (!imported.ok) throw RpcFault(-32802, imported.error.value("message", string("Project material import failed")), imported.error);
    if (!current_maps.empty()) {
        session.provider_facts["sourceMaps"] = current_maps;
        for (const auto& map : current_maps) for (const char* key : {"originalUri", "generatedUri"}) {
            const auto map_uri = document_uri_key(map.at(key).get<string>());
            const auto* document = editor_document(session.documents, map_uri);
            if (document && !editor_document(session.provider_facts.at("documents"), map_uri)) session.provider_facts["documents"][map_uri] = {
                {"version", document->at("version")}, {"snapshot", session.snapshot}, {"sourceText", document->at("text")},
                {"language", key == string("originalUri") ? "cpp2" : "cpp"}, {"types", Json::array()}, {"symbols", Json::array()}, {"imports", Json::array()}, {"diagnostics", Json::array()}};
        }
    }
    session.analyzer_materials = Json::array();
    const auto add = [&](const Json& report) { session.analyzer_materials.push_back({{"snapshot", session.snapshot}, {"report", report}, {"documents", bindings}, {"directory", context.at("directory")}, {"projectContext", context}}); };
    if (unit.contains("semantic") && unit.at("semantic").value("status", string{}) == "collected") add(unit.at("semantic").at("report"));
    if (unit.contains("report") && (!unit.contains("semantic") || unit.at("report").value("format", string{}) != "cxc.editor-facts.v1")) add(unit.at("report"));
    session.provider_facts["dependencyGraph"] = Json::array();
    Json dependencies = context.at("dependencies");
    for (const auto& value : input_paths(unit.value("inputMaterials", Json::array()))) dependencies.push_back(value);
    for (const auto& [bound_uri, ignored] : bindings.items()) { (void)ignored; session.provider_facts["dependencyGraph"].push_back({{"uri", bound_uri}, {"dependencies", dependencies}}); }
    refresh_local_documents(session);
    const auto* requested_facts = current_editor_provider_document(session, uri);
    const bool requested_available = requested_facts && requested_facts->contains("types") && !requested_facts->at("types").empty();
    return {{"status", "accepted"}, {"snapshot", session.snapshot}, {"context", context}, {"compilerExecuted", refresh}, {"requestedDocumentTypeObservations", requested_available},
        {"documents", session.provider_facts.at("documents").size()}, {"limitations", session.provider_facts.value("limitations", Json::array())},
        {"requestedVersion", requested.at("version")}, {"preservedExactSourceMaps", current_maps.size()}, {"originalCpp2Mapping", "requires-existing-exact-current-source-map"}};
}
}
