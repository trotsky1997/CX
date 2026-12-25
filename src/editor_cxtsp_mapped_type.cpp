// SPDX-License-Identifier: Apache-2.0
#include "editor_cxtsp.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include "editor_current.hpp"
#include <algorithm>

namespace cx::editor {
bool cxtsp_native_type(const Json& type) { return type.is_object() && type.value("kind", string{}) == "cx.native-type/1"; }
static bool exact_range(const Session& session, const string& uri, const Json& range) {
    const auto* open = editor_document(session.documents, uri);
    if (!open || !open->contains("text") || !open->at("text").is_string() || !range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    try {
        const auto& text = open->at("text").get_ref<const string&>();
        const auto begin = position_offset(text, range.at("start")), end = position_offset(text, range.at("end"));
        return begin <= end && offset_position(text, begin) == range.at("start") && offset_position(text, end) == range.at("end");
    } catch (const std::exception&) { return false; }
}
const Json* cxtsp_bound_document(const Session& session, const string& uri) {
    const auto* document = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    return document && facts && facts->contains("sourceText") && facts->at("sourceText") == document->at("text") &&
        session.provider_facts.contains("snapshot") && session.provider_facts.at("snapshot") == session.snapshot ? facts : nullptr;
}
namespace {
struct MappedTypeSelection {
    std::optional<Json> value;
    bool ambiguous = false;
};
MappedTypeSelection selected_mapped_type(const Session& session, const Json& params, const string& field) {
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot) throw RpcFault(-32802, "CXTSP snapshot is stale");
    const Json* target = params.contains("arg") ? &params.at("arg") : params.contains("node") ? &params.at("node") : nullptr;
    if (!target || !target->is_object() || !target->contains("uri") || !target->at("uri").is_string() || !target->contains("range")) return {};
    const auto uri = document_uri_key(target->at("uri").get<string>());
    if (!exact_range(session, uri, target->at("range"))) throw RpcFault(-32602, "CXTSP query range must address the exact current buffer");
    const auto* original = cxtsp_bound_document(session, uri);
    if (!original || !session.provider_facts.contains("documents")) return {};
    const auto* open = editor_document(session.documents, uri);
    if (original->value("language", string{}) != "cpp2" && open->value("languageId", string{}) != "cpp2" && !uri.ends_with(".cpp2")) return {};
    std::optional<Json> found;
    for (const auto& [generated_uri, document] : session.provider_facts.at("documents").items()) {
        if (document_uri_key(generated_uri) == uri || !cxtsp_bound_document(session, generated_uri) || !document.contains("types")) continue;
        for (const auto& observation : document.at("types")) {
            if (!observation.contains("range") || !observation.contains(field) || !cxtsp_native_type(observation.at(field)) || !exact_range(session, generated_uri, observation.at("range"))) continue;
            const auto mapped = cxlsp_location(session, {{"uri", generated_uri}, {"range", observation.at("range")}});
            if (!mapped || document_uri_key(mapped->at("uri").get<string>()) != uri) continue;
            const auto& mapped_range=mapped->at("range");
            const auto& requested_range=target->at("range");
            if(mapped_range!=requested_range) {
                if(!observation.contains("cx") || !observation.at("cx").is_object() ||
                    observation.at("cx").value("rangeMeaning",string{})!="compiler-identifier-byte-range" ||
                    requested_range.at("start")!=requested_range.at("end")) continue;
                const auto& source_text=open->at("text").get_ref<const string&>();
                const auto begin=position_offset(source_text,mapped_range.at("start"));
                const auto end=position_offset(source_text,mapped_range.at("end"));
                const auto at=position_offset(source_text,requested_range.at("start"));
                if(at<begin || at>=end) continue;
            }
            auto type = observation.at(field);
            type["sourceMapping"] = {{"kind", "exact"}, {"generatedUri", generated_uri}, {"generatedRange", observation.at("range")},
                {"originalUri", uri}, {"originalRange", mapped_range}, {"snapshot", session.snapshot}};
            if (found && *found != type) return {std::nullopt, true};
            found = std::move(type);
        }
    }
    return {std::move(found), false};
}
} // namespace

std::optional<Json> cxtsp_mapped_type(const Session& session, const Json& params, const string& field) {
    auto selected = selected_mapped_type(session, params, field);
    if (selected.ambiguous) throw RpcFault(-32802, "Conflicting Cpp2 type observations map to the same source range");
    return std::move(selected.value);
}

Json cxtsp_snapshot_query(const Session& session, const Json& params) {
    auto result = native_snapshot_query(session, params);
    if (result.value("status", string{}) == "staleSnapshot") return result;
    const auto uri = document_uri_key(params.at("textDocument").at("uri").get<string>());
    if (!cxtsp_bound_document(session, uri)) {
        for (const char* field : {"computedType", "declaredType", "expectedType"}) result[field] = nullptr;
        result["declarations"] = Json::array(); result.erase("ambiguousTypes"); result["status"] = "typeAbsent";
        result["reason"] = "No exact current native provider document"; return result;
    }
    auto query = params;
    query["arg"] = {{"uri", params.at("textDocument").at("uri")}, {"range", params.at("range")}};
    auto ambiguous = result.value("ambiguousTypes", Json::array());
    bool available = false;
    for (const auto& [field, destination] : {std::pair{"computed", "computedType"}, std::pair{"declared", "declaredType"}, std::pair{"expected", "expectedType"}}) {
        if (std::find(ambiguous.begin(), ambiguous.end(), destination) != ambiguous.end()) continue;
        if (!cxtsp_native_type(result.at(destination))) result[destination] = nullptr;
        if (result.at(destination).is_null()) {
            auto mapped = selected_mapped_type(session, query, field);
            if (mapped.ambiguous) {
                ambiguous.push_back(destination);
                continue;
            }
            if (mapped.value) result[destination] = std::move(*mapped.value);
        }
        available = available || !result.at(destination).is_null();
    }
    if (!ambiguous.empty()) {
        result["ambiguousTypes"] = Json::array();
        for (const char* role : {"declaredType","computedType","expectedType"})
            if (std::find(ambiguous.begin(), ambiguous.end(), role) != ambiguous.end())
                result["ambiguousTypes"].push_back(role);
    }
    result["status"] = !ambiguous.empty() ? "typeAmbiguous" : available ? "ok" : "typeAbsent";
    result["provider"] = "cxtsp";
    return result;
}
} // namespace cx::editor
