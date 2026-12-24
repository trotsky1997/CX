// SPDX-License-Identifier: Apache-2.0
#include "editor_analyzer.hpp"
#include "editor_current.hpp"
#include <cx/analyzer/context.hpp>
namespace cx::editor {
namespace {
analyzer::Snapshot snapshot(const Session& session, const Json* bindings = nullptr) {
    analyzer::Snapshot value; value.id = session.snapshot; value.directory = session.root;
    const auto& documents = bindings ? *bindings : session.documents;
    for (const auto& [uri, document] : documents.items()) {
        const auto* current = editor_document(session.documents, uri);
        if (!current || !document.is_object() || !document.contains("text") || !document.at("text").is_string() || !document.contains("version") ||
            current->at("version") != document.at("version") || current->at("text") != document.at("text")) throw RpcFault(-32802, "Analyzer source bindings are not current");
        const auto language = current->value("languageId", uri.ends_with(".cpp2") ? string("cpp2") : string("cpp"));
        if (language != "cpp" && language != "c++" && language != "cpp2" && language != "c") continue;
        value.documents.push_back({u8(document_file_path(uri)), document.at("text").get<string>(), document.at("version").get<std::int64_t>(), language});
    }
    return value;
}
analyzer::Context typed_context(const Session& session) {
    analyzer::Context context(snapshot(session));
    if (session.provider_facts.is_object() && session.provider_facts.contains("snapshot") && session.provider_facts.at("snapshot") == session.snapshot)
        context.import_report(session.provider_facts, "current-bound-editor-provider", session.root);
    return context;
}
analyzer::Context compiler_context(const Session& session, const Json& material) {
    if (!material.is_object() || !material.contains("snapshot") || material.at("snapshot") != session.snapshot || !material.contains("documents") || !material.at("documents").is_object())
        throw RpcFault(-32802, "Compiler analysis material belongs to another snapshot");
    analyzer::Context context(snapshot(session, &material.at("documents")));
    context.import_report(material.at("report"), "explicit-current-CXC-report", path(material.value("directory", u8(session.root))));
    return context;
}
}
bool analyzer_enabled(const Session& session) {
    if (!session.configuration.is_object() || !session.configuration.contains("cxlsp") || !session.configuration.at("cxlsp").is_object()) return session.native_tsp;
    const auto& configuration = session.configuration.at("cxlsp");
    if (!configuration.contains("analyzer")) return session.native_tsp;
    const auto& value = configuration.at("analyzer");
    return value.is_boolean() ? value.get<bool>() : value.is_object() && value.contains("enabled") && value.at("enabled") == true;
}
Json editor_analyzer_request(const Session& session, const string& method, const Json& params) {
    if (method == "cx/analyzerCapabilities") {
        auto result = analyzer::Context::capabilities(); result["enabled"] = analyzer_enabled(session); result["readOnly"] = true; return result;
    }
    if (!analyzer_enabled(session)) return {{"status", "disabled"}, {"snapshot", session.snapshot}, {"reason", "Enable cxlsp.analyzer explicitly to read current analysis facts"}};
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot) throw RpcFault(-32802, "Analyzer snapshot is stale");
    try {
        if (method == "cx/analyze") {
            auto result = typed_context(session).analyze();
            result["compilerAnalyses"] = Json::array();
            for (const auto& material : session.analyzer_materials) {
                if (!material.is_object() || !material.contains("snapshot") || material.at("snapshot") != session.snapshot) continue;
                auto analysis = compiler_context(session, material).analyze();
                const auto context_id = "compiler-" + std::to_string(result.at("compilerAnalyses").size());
                for (const char* field : {"diagnostics", "pathReasons", "limitations"}) for (auto item : analysis.at(field)) {
                    item["analysisContext"] = context_id; result[field].push_back(std::move(item));
                }
                if (analysis.at("status") == "reported-errors") result["status"] = "reported-errors";
                else if (result.at("status") == "unknown" && analysis.at("status") != "unknown") result["status"] = "observed-subset";
                result["compilerAnalyses"].push_back(std::move(analysis));
            }
            return result;
        }
        if (method != "cx/analyzerQuery") throw RpcFault(-32601, "Unsupported analyzer request");
        auto query = params;
        query["snapshot"] = session.snapshot;
        if (params.contains("compilerMaterial")) {
            if (!params.at("compilerMaterial").is_number_integer() || params.at("compilerMaterial").get<std::int64_t>() < 0 || params.at("compilerMaterial").get<std::uint64_t>() >= session.analyzer_materials.size())
                throw RpcFault(-32602, "compilerMaterial must identify a current explicitly imported compiler material");
            return compiler_context(session, session.analyzer_materials.at(params.at("compilerMaterial").get<std::size_t>())).query(query);
        }
        string uri;
        const auto& document = current_editor_document(session, params, uri);
        query["source"] = u8(document_file_path(uri)); query["version"] = document.at("version");
        if (params.contains("position")) query["offset"] = position_offset(document.at("text").get_ref<const string&>(), params.at("position"));
        return typed_context(session).query(query);
    } catch (const analyzer::Error& error) { throw RpcFault(-32602, error.what(), {{"code", error.code}}); }
}
std::optional<Json> editor_analyzer_type(const Session& session, const string& uri, const Json& range, const string& field) {
    if (!analyzer_enabled(session)) return std::nullopt;
    const auto* document = editor_document(session.documents, uri);
    if (!document || !range.is_object() || !range.contains("start")) return Json(nullptr);
    const auto offset = position_offset(document->at("text").get_ref<const string&>(), range.at("start"));
    if (!range.contains("end")) return Json(nullptr);
    const auto end = position_offset(document->at("text").get_ref<const string&>(), range.at("end"));
    if (end < offset) throw RpcFault(-32602, "Analyzer type range is reversed");
    try {
        auto result = typed_context(session).query({{"kind", "type"}, {"source", u8(document_file_path(uri))}, {"version", document->at("version")}, {"offset", offset}, {"snapshot", session.snapshot}});
        Json selected = nullptr;
        for (const auto& observation : result.at("observations")) {
            const auto begin=observation.at("offset").get<std::size_t>();
            const auto length=observation.at("length").get<std::size_t>();
            const bool exact=begin==offset && length==end-offset;
            const bool point=end==offset && length && offset>=begin && offset-begin<length;
            if (!exact && !point) continue;
            if (!observation.contains(field) || observation.at(field).is_null()) continue;
            if (!selected.is_null() && selected != observation.at(field)) throw RpcFault(-32802, "Current analyzer facts contain conflicting native type observations");
            selected = observation.at(field);
        }
        return selected.is_null() ? std::nullopt : std::optional<Json>{selected};
    } catch (const analyzer::Error& error) { throw RpcFault(-32602, error.what(), {{"code", error.code}}); }
}
}
