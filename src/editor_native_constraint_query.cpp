// SPDX-License-Identifier: Apache-2.0
#include "editor_native_constraint_query.hpp"
#include "editor_current.hpp"

#include <set>

namespace cx::editor {
namespace {

Json result_base(const Session& session, const string& status) {
    return Json{{"snapshot", session.snapshot}, {"status", status},
                {"reportUnit", nullptr}, {"typeId", nullptr},
                {"constraints", Json::array()}, {"moduleContext", nullptr},
                {"callContext", nullptr}};
}

bool nonempty_string(const Json& value) {
    return value.is_string() && !value.get<string>().empty();
}

bool has_snapshot(const Json& record, std::uint64_t snapshot) {
    return record.is_object() && record.contains("snapshot") &&
           record["snapshot"].is_number_integer() &&
           (record["snapshot"].is_number_unsigned() || record["snapshot"].get<std::int64_t>() >= 0) &&
           record["snapshot"].get<std::uint64_t>() == snapshot;
}

bool matches_context(const Json& record, const string& unit, const string& type_id) {
    return record.is_object() && record.contains("reportUnit") &&
           record["reportUnit"].is_string() && record["reportUnit"].get<string>() == unit &&
           record.contains("typeId") && record["typeId"].is_string() &&
           record["typeId"].get<string>() == type_id;
}

const Json* native_exception_context(const Json& entry,const Json& metadata,const Json& type,
                                     const string& role) {
    if ((!role.empty() && role != "declared") ||
        metadata.value("origin", string{}) != "cxc.editor-facts.v1" ||
        metadata.value("observationKind", string{}) != "declaration" ||
        !metadata.contains("exceptionContext") || !metadata.at("exceptionContext").is_object() ||
        !metadata.contains("entity") || !metadata.at("entity").is_object() ||
        !entry.contains("declared") || entry.at("declared") != type || !type.is_object() ||
        type.value("kind", string{}) != "cx.native-type/1" || type.value("provider", string{}) != "cxc" ||
        type.value("typeKindName", string{}) != "function") return nullptr;
    const auto& evidence=metadata.at("exceptionContext");
    const auto& entity=metadata.at("entity");
    if (evidence.value("origin", string{}) != "cxc.editor-facts.v1" ||
        !evidence.contains("provenance") || !evidence.at("provenance").is_object() ||
        !evidence.contains("reportUnit") || !evidence.at("reportUnit").is_string() ||
        evidence.at("reportUnit").get_ref<const string&>().empty() ||
        !evidence.contains("reportTypeId") || !evidence.at("reportTypeId").is_number_integer() ||
        !evidence.contains("reportEntityId") || !evidence.at("reportEntityId").is_number_integer() ||
        entity.value("isFunction", Json{}) != true ||
        !entity.contains("reportUnit") || entity.at("reportUnit") != evidence.at("reportUnit") ||
        !entity.contains("reportEntityId") || entity.at("reportEntityId") != evidence.at("reportEntityId") ||
        !type.contains("reportUnit") || type.at("reportUnit") != evidence.at("reportUnit") ||
        !type.contains("reportTypeId") || type.at("reportTypeId") != evidence.at("reportTypeId")) return nullptr;
    const auto& provenance = evidence.at("provenance");
    bool have = false;
    if (evidence.contains("declaredNoexcept")) {
        if (!evidence.at("declaredNoexcept").is_boolean() ||
            provenance.value("declaredNoexcept",string{}) != "observations[].declaredNoexcept") return nullptr;
        have = true;
    }
    if (evidence.contains("entityNoexceptState")) {
        if (!evidence.at("entityNoexceptState").is_number_integer() ||
            !entity.contains("noexceptState") || entity.at("noexceptState") != evidence.at("entityNoexceptState") ||
            provenance.value("entityNoexceptState",string{}) != "entities[].noexceptState") return nullptr;
        have = true;
    }
    if (evidence.contains("typeNoexceptKind")) {
        if (!evidence.at("typeNoexceptKind").is_string() ||
            !type.contains("typeAttributes") || !type.at("typeAttributes").is_object() ||
            !type.at("typeAttributes").contains("noexceptKind") ||
            type.at("typeAttributes").at("noexceptKind") != evidence.at("typeNoexceptKind") ||
            provenance.value("typeNoexceptKind",string{}) != "types[].typeAttributes.noexceptKind") return nullptr;
        have = true;
    }
    return have ? &evidence : nullptr;
}

const Json* native_declaration_context(const Json& entry,const Json& metadata,const Json& type,
                                      const string& role) {
    if ((!role.empty() && role != "declared") ||
        metadata.value("origin", string{}) != "cxc.editor-facts.v1" ||
        metadata.value("observationKind", string{}) != "declaration" ||
        !metadata.contains("declarationContext") || !metadata.at("declarationContext").is_object() ||
        !metadata.contains("entity") || !metadata.at("entity").is_object() ||
        !entry.contains("declared") || entry.at("declared") != type || !type.is_object() ||
        type.value("kind", string{}) != "cx.native-type/1" || type.value("provider", string{}) != "cxc")
        return nullptr;
    const auto& evidence = metadata.at("declarationContext");
    const auto& entity = metadata.at("entity");
    if (evidence.value("origin", string{}) != "cxc.editor-facts.v1" ||
        !evidence.contains("reportUnit") || !nonempty_string(evidence.at("reportUnit")) ||
        !evidence.contains("reportTypeId") || !evidence.at("reportTypeId").is_number_integer() ||
        !evidence.contains("reportEntityId") || !evidence.at("reportEntityId").is_number_integer() ||
        entity.value("identityScope", string{}) != "report" ||
        entity.value("reportUnit", Json{}) != evidence.at("reportUnit") ||
        entity.value("reportEntityId", Json{}) != evidence.at("reportEntityId") ||
        type.value("reportUnit", Json{}) != evidence.at("reportUnit") ||
        type.value("reportTypeId", Json{}) != evidence.at("reportTypeId") ||
        !evidence.contains("provenance") || !evidence.at("provenance").is_object()) return nullptr;
    const auto& provenance = evidence.at("provenance");
    bool have = false;
    for (auto [field,limit] : {std::pair{"storageFlags",255}, std::pair{"constexprState",2}}) {
        if (!evidence.contains(field)) continue;
        const auto& value = evidence.at(field);
        if (!value.is_number_integer() || value < 0 || value > limit ||
            entity.value(field,Json{}) != value ||
            provenance.value(field,string{}) != string("entities[].")+field) return nullptr;
        have = true;
    }
    for (const char* field : {"isVariable","isFunction"}) {
        if (!evidence.contains(field)) continue;
        if (!evidence.at(field).is_boolean() || entity.value(field,Json{}) != evidence.at(field) ||
            provenance.value(field,string{}) != string("entities[].")+field) return nullptr;
    }
    return have ? &evidence : nullptr;
}

bool valid_native_record(const Json& record) {
    if (!record.is_object() || !record.contains("kind") || !record["kind"].is_string())
        return false;
    const auto kind = record["kind"].get<string>();
    return kind == "constraint" || kind == "moduleContext" || kind == "callContext";
}

} // namespace

Json native_constraint_query(const Session& session, const Json& params) {
    Json result = result_base(session, "unknown");
    if (!params.is_object() || !params.contains("reportUnit") ||
        !params.contains("typeId") || !nonempty_string(params["reportUnit"]) ||
        !nonempty_string(params["typeId"])) {
        result["status"] = "unsupported";
        result["reason"] = "reportUnit and typeId are required as explicit CXC identifiers";
        return result;
    }

    const string unit = params["reportUnit"].get<string>();
    const string type_id = params["typeId"].get<string>();
    result["reportUnit"] = unit;
    result["typeId"] = type_id;

    if (params.contains("snapshot") &&
        (!params["snapshot"].is_number_integer() || (!params["snapshot"].is_number_unsigned() && params["snapshot"].get<std::int64_t>() < 0) ||
         params["snapshot"].get<std::uint64_t>() != session.snapshot)) {
        result["status"] = "stale";
        result["reason"] = "The requested snapshot is not current";
        return result;
    }

    // Records are deliberately passed by the caller. Session facts are not
    // treated as native CXC facts unless exposed under this explicit field.
    if (!params.contains("nativeFacts")) {
        result["status"] = "unsupported";
        result["reason"] = "No explicit nativeFacts were supplied";
        return result;
    }
    const Json& facts = params["nativeFacts"];
    if (!facts.is_object() || !facts.contains("snapshot") ||
        !facts["snapshot"].is_number_integer() || (!facts["snapshot"].is_number_unsigned() && facts["snapshot"].get<std::int64_t>() < 0) ||
        facts["snapshot"].get<std::uint64_t>() != session.snapshot) {
        result["status"] = "stale";
        result["reason"] = "nativeFacts are not bound to the current snapshot";
        return result;
    }
    if (!facts.contains("records") || !facts["records"].is_array()) {
        result["status"] = "unsupported";
        result["reason"] = "nativeFacts.records must be an array of native CXC records";
        return result;
    }

    bool matched = false;
    bool malformed = false;
    std::set<string> seen_constraints;
    for (const auto& record : facts["records"]) {
        if (!valid_native_record(record)) {
            malformed = true;
            continue;
        }
        if (!has_snapshot(record, session.snapshot)) {
            malformed = true;
            continue;
        }
        if (!matches_context(record, unit, type_id)) continue;
        matched = true;
        const auto kind = record["kind"].get<string>();
        if (kind == "constraint") {
            if (!record.contains("value") || !record["value"].is_object()) {
                malformed = true;
                continue;
            }
            const string key = record["value"].dump();
            if (seen_constraints.insert(key).second) result["constraints"].push_back(record["value"]);
        } else if (kind == "moduleContext") {
            if (!record.contains("value") || !record["value"].is_object()) {
                malformed = true;
                continue;
            }
            if (result["moduleContext"].is_null()) result["moduleContext"] = record["value"];
            else if (result["moduleContext"] != record["value"]) malformed = true;
        } else {
            if (!record.contains("value") || !record["value"].is_object()) {
                malformed = true;
                continue;
            }
            if (result["callContext"].is_null()) result["callContext"] = record["value"];
            else if (result["callContext"] != record["value"]) malformed = true;
        }
    }

    if (malformed) {
        result["status"] = "unsupported";
        result["reason"] = "One or more native CXC records are malformed, stale, or conflicting";
        return result;
    }
    if (!matched) {
        result["reason"] = "No native CXC records match this reportUnit and typeId";
        return result;
    }
    result["status"] = "ok";
    return result;
}

Json native_context_query(const Session& session, const Json& params) {
    string uri;
    const auto& document = current_editor_document(session, params, uri);
    Json result{{"status", "unavailable"}, {"snapshot", session.snapshot}, {"uri", uri},
        {"version", document.at("version")}, {"contexts", Json::array()}, {"satisfiability", "unavailable"}};
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot) {
        result["status"] = "stale"; result["reason"] = "The workspace snapshot is no longer current"; return result;
    }
    if (params.contains("nativeFacts")) throw RpcFault(-32602, "Protocol queries use the current bound provider facts");
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != document.at("text") ||
        !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot) {
        result["reason"] = "No exact-buffer native facts are bound to this snapshot"; return result;
    }
    const auto& text = document.at("text").get_ref<const string&>();
    std::optional<std::size_t> point;
    if (params.contains("position")) point = position_offset(text, params.at("position"));
    const auto requested_unit = params.value("reportUnit", string{});
    const auto requested_type = params.value("typeId", string{});
    string requested_role;
    if (params.contains("typeRole")) {
        if (!params.at("typeRole").is_string()) throw RpcFault(-32602, "typeRole must be computed, declared, or expected");
        requested_role = params.at("typeRole").get<string>();
        if (requested_role != "computed" && requested_role != "declared" && requested_role != "expected")
            throw RpcFault(-32602, "typeRole must be computed, declared, or expected");
    }
    if (!point && (requested_unit.empty() || requested_type.empty()))
        throw RpcFault(-32602, "Supply a current document position or explicit reportUnit and typeId");
    std::set<string> seen;
    const auto append = [&](const Json& entry, const Json& metadata, const Json& native_type) {
        if (!entry.is_object() || !entry.contains("range") || !metadata.is_object()) return;
        if (entry.contains("uri") && (!entry.at("uri").is_string() ||
            document_uri_key(entry.at("uri").get<string>()) != uri)) return;
        if (entry.contains("version") && (!entry.at("version").is_number_integer() ||
            !document.at("version").is_number_integer() || entry.at("version") != document.at("version"))) return;
        const auto* exception = native_exception_context(entry,metadata,native_type,requested_role);
        const auto* declaration = native_declaration_context(entry,metadata,native_type,requested_role);
        const Json* scope = nullptr;
        if (point && requested_role.empty() && native_type.is_null() &&
            entry.value("rangeMeaning",Json{}) == "compiler-source-point" &&
            metadata.contains("scopeLookupContext") && metadata.at("scopeLookupContext").is_object()) {
            const auto& lookup = metadata.at("scopeLookupContext");
            if (lookup.value("origin",Json{}) == "cxc.editor-facts.v1" &&
                lookup.value("status",Json{}) == "computed" &&
                lookup.contains("reportUnit") && nonempty_string(lookup.at("reportUnit")) &&
                entry.value("reportUnit",Json{}) == lookup.at("reportUnit") &&
                lookup.value("sourceUri",Json{}) == uri &&
                lookup.contains("sourceVersion") && lookup.at("sourceVersion").is_number_integer() &&
                lookup.at("sourceVersion") == document.at("version") &&
                lookup.contains("record") && lookup.at("record").is_object() &&
                lookup.at("record").value("extent",Json{}) == "point") {
                const auto& record = lookup.at("record");
                bool valid = !record.contains("range") && record.contains("name") &&
                    nonempty_string(record.at("name")) && record.contains("state") &&
                    nonempty_string(record.at("state"));
                for (const char* field : {"scopeId","resolvedScopeId","matchCount","unsupportedFlags"})
                    if (!record.contains(field) || !record.at(field).is_number_integer() ||
                        record.at(field) < 0) valid = false;
                if (valid) scope = &lookup;
            }
        }
        if (!metadata.contains("constraintContext") && !metadata.contains("callContext") &&
            !metadata.contains("ownershipContext") && !exception && !declaration && !scope) return;
        const auto& range = entry.at("range");
        const auto begin = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        if (scope && begin != end) scope = nullptr;
        if (!scope && !metadata.contains("constraintContext") && !metadata.contains("callContext") &&
            !metadata.contains("ownershipContext") && !exception && !declaration) return;
        if (end < begin || (point && !(begin == end ? *point == begin : begin <= *point && *point < end))) return;
        string unit;
        Json type_id = nullptr;
        if (native_type.is_object() && native_type.value("kind", string{}) == "cx.native-type/1") {
            if (native_type.contains("reportUnit") && native_type.at("reportUnit").is_string()) unit = native_type.at("reportUnit").get<string>();
            if (native_type.contains("reportTypeId")) type_id = native_type.at("reportTypeId");
        }
        if (!requested_role.empty() && (unit.empty() || type_id.is_null())) return;
        if (unit.empty() && entry.contains("reportUnit") && entry.at("reportUnit").is_string()) unit = entry.at("reportUnit").get<string>();
        if (unit.empty() && metadata.contains("constraintContext") && metadata.at("constraintContext").is_object()) {
            const auto& constraint = metadata.at("constraintContext");
            if (constraint.contains("reportUnit") && constraint.at("reportUnit").is_string()) unit = constraint.at("reportUnit").get<string>();
        }
        if (unit.empty()) return;
        if (!requested_unit.empty() && requested_unit != unit) return;
        const auto id_text = type_id.is_string() ? type_id.get<string>() : type_id.dump();
        if (!requested_type.empty() && (type_id.is_null() || requested_type != id_text)) return;
        const auto meaning = entry.value("rangeMeaning", metadata.value("rangeMeaning", string("compiler-source-point")));
        Json context{{"reportUnit", unit}, {"typeId", type_id}, {"range", range},
            {"rangeMeaning", meaning}};
        if (!requested_role.empty()) context["typeRole"] = requested_role;
        for (const char* field : {"constraintContext", "callContext", "ownershipContext"})
            if (metadata.contains(field)) context[field] = metadata.at(field);
        if (exception) context["exceptionContext"] = *exception;
        if (declaration) context["declarationContext"] = *declaration;
        if (scope) context["scopeLookupContext"] = *scope;
        if (seen.insert(context.dump()).second) result["contexts"].push_back(std::move(context));
    };
    if (facts->contains("types")) for (const auto& entry : facts->at("types")) {
        if (!entry.is_object() || !entry.contains("cx")) continue;
        Json type = nullptr;
        if (!requested_role.empty()) {
            if (!entry.contains(requested_role) || !entry.at(requested_role).is_object()) continue;
            type = entry.at(requested_role);
        } else for (const char* field : {"computed", "declared", "expected"})
            if (entry.contains(field) && entry.at(field).is_object()) { type = entry.at(field); break; }
        append(entry, entry.at("cx"), type);
    }
    if (requested_role.empty() && facts->contains("nativeContexts"))
        for (const auto& entry : facts->at("nativeContexts")) append(entry, entry, nullptr);
    if (!result.at("contexts").empty()) result["status"] = "ok";
    else result["reason"] = "The bound provider has no native context at this location or report type";
    return result;
}

} // namespace cx::editor
