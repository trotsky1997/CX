// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_import.hpp"
#include "editor_cxc_facts.hpp"
#include "editor_current.hpp"
#include "editor_tsp_python_type_records.hpp"

namespace cx::editor {
namespace {
Json error(const string& code, const string& message) { return {{"code", code}, {"message", message}}; }
}
TspImportResult import_tsp_type_facts(Session& session, const Json& report, const Json& documents,
                                      std::uint64_t snapshot, const Path& directory) {
    TspImportResult result;
    result.snapshot = session.snapshot;
    if (session.shutdown || session.exit) { result.error = error("session_closed", "Editor session is closed"); return result; }
    if (snapshot != session.snapshot) { result.error = error("stale_snapshot", "Import snapshot does not match the session"); return result; }
    if (!documents.is_object() || documents.empty()) { result.error = error("invalid_documents", "Explicit current document bindings are required"); return result; }
    const bool python = report.is_object() && report.value("format", string{}) == "cx-python-type-records/1";
    if (session.native_tsp && (python || report.value("language", string{}) == "python")) {
        result.error = error("unsupported_language", "CXTSP accepts C++/Cpp2 native facts; select explicit Python compatibility"); return result;
    }
    if (report.is_object() && (python || report.value("format", string{}) == "cx-editor-facts/1") &&
        report.contains("snapshot") && report["snapshot"] != snapshot) {
        result.error = error("stale_snapshot", "Provider report carries another snapshot"); return result;
    }
    for (auto it = documents.begin(); it != documents.end(); ++it) {
        const auto* current = editor_document(session.documents, it.key());
        if (!current || !it.value().is_object() || !it.value().contains("version") || !it.value().contains("text") ||
            current->at("version") != it.value()["version"] || current->at("text") != it.value()["text"]) {
            result.error = error("stale_document", "Compiler input binding differs from the current open document"); return result;
        }
    }
    try {
        const auto next = session.snapshot + 1;
        auto raw = python ? python_type_record_facts(report) : cxc_type_facts(report, documents, next, directory);
        auto facts = normalize_facts(raw);
        facts["snapshot"] = next;
        if (raw.contains("overloads")) facts["overloads"] = raw["overloads"];
        for (auto it = facts["documents"].begin(); it != facts["documents"].end(); ++it) {
            const auto* binding = editor_document(documents, it.key());
            const auto* current = editor_document(session.documents, it.key());
            if (!binding || !current || !it.value().contains("version") || it.value()["version"] != current->at("version")) {
                result.error = error("unbound_document", "Provider facts require an explicit current document binding"); return result;
            }
            if (it.value().contains("snapshot") && it.value()["snapshot"] != snapshot) {
                result.error = error("stale_snapshot", "Provider document carries another snapshot"); return result;
            }
            if (it.value().contains("sourceText") && it.value().at("sourceText") != binding->at("text")) {
                result.error = error("stale_document", "Provider exact sourceText differs from the bound current document"); return result;
            }
            it.value()["snapshot"] = next;
            it.value()["sourceText"] = binding->at("text");
        }
        session.provider_facts = std::move(facts);
        session.snapshot = next;
        session.analyzer_materials = Json::array();
        if (!python && report.is_object() && (report.value("format", string{}) == "cxc.editor-facts.v1" || report.value("format", string{}) == "cx-compile-facts/1" || report.value("factsSchema", string{}) == "cxc.lowir-facts.v1"))
            session.analyzer_materials.push_back({{"report", report}, {"documents", documents}, {"snapshot", next}, {"directory", u8(directory.empty() ? session.root : directory)}});
        if (session.local_provider) refresh_local_documents(session);
        else session.facts = session.provider_facts;
        result.snapshot = next;
        result.facts = session.facts;
        result.ok = true;
        return result;
    } catch (const std::exception& failure) {
        result.error = error(python ? "python_import_failed" : "cxc_import_failed", failure.what());
        return result;
    }
}
Json imported_tsp_computed(Session& session, const Json& params) {
    return tsp_request(session, "typeServer/getComputedType", params);
}
Json imported_tsp_declared(Session& session, const Json& params) {
    return tsp_request(session, "typeServer/getDeclaredType", params);
}
Json imported_tsp_expected(Session& session, const Json& params) {
    return tsp_request(session, "typeServer/getExpectedType", params);
}
}

