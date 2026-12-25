// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_snapshot_query.hpp"
#include "editor_current.hpp"
#include "editor_tsp_python_type_records.hpp"

#include <cstdint>
#include <algorithm>
#include <vector>
#include <limits>
#include <map>
#include <set>

namespace cx::editor {
namespace {

bool unsigned_integer(const Json& value) {
    return value.is_number_integer() && !value.is_boolean() &&
        (value.is_number_unsigned() || value.get<std::int64_t>() >= 0);
}

bool valid_position(const Json& value) {
    return value.is_object() && value.contains("line") && value.contains("character") &&
        unsigned_integer(value.at("line")) && unsigned_integer(value.at("character"));
}

bool valid_range(const Json& value) {
    if (!value.is_object() || !value.contains("start") || !value.contains("end") ||
        !valid_position(value.at("start")) || !valid_position(value.at("end"))) return false;
    const auto& start = value.at("start");
    const auto& end = value.at("end");
    const auto sl = start.at("line").get<std::uint64_t>();
    const auto el = end.at("line").get<std::uint64_t>();
    return sl < el || (sl == el && start.at("character").get<std::uint64_t>() <=
        end.at("character").get<std::uint64_t>());
}

Json result_for(const Session& session, const string& uri, const char* status) {
    return Json{{"snapshot", session.snapshot}, {"uri", uri}, {"status", status},
                {"declaredType", nullptr}, {"computedType", nullptr},
                {"expectedType", nullptr}, {"declarations", Json::array()}};
}

bool snapshot_matches(const Json& object, std::uint64_t snapshot) {
    if (!object.is_object()) return false;
    if (!object.contains("snapshot") || object.at("snapshot").is_null()) return true;
    const auto& value = object.at("snapshot");
    return unsigned_integer(value) && value.get<std::uint64_t>() == snapshot;
}

// Exact, owning native observations retain report-local identity. Comparing
// only spelling would invent identity between unrelated compiler contexts.
bool explicit_cxc_type(const Json& value) {
    return value.is_object() && value.value("kind", string{}) == "cx.native-type/1" &&
        value.value("provider", string{}) == "cxc" &&
        value.value("origin", string{}) == "cxc.editor-facts.v1" &&
        value.contains("reportTypeId") && unsigned_integer(value.at("reportTypeId")) &&
        value.contains("reportUnit") && value.at("reportUnit").is_string() &&
        !value.at("reportUnit").get_ref<const string&>().empty();
}

// The CXC fundamental leaf descriptor contains no report-local child IDs.
// Scope this exception to the exact observed producer schema, same owning
// unit and declared physical range. It is descriptor agreement, not type
// graph identity, ABI equivalence or spelling-only equivalence.
std::optional<Json> fundamental_leaf_descriptor(const Json& value) {
    if (!explicit_cxc_type(value) || value.size()!=17 ||
        value.at("reportTypeId")==0 ||
        value.value("typeKindName", string{})!="fundamental" ||
        !value.contains("typeKind") || !unsigned_integer(value.at("typeKind")) || value.at("typeKind")!=0 ||
        !value.contains("cv") || !unsigned_integer(value.at("cv")) || value.at("cv")>255 ||
        !value.contains("refQualifier") || !unsigned_integer(value.at("refQualifier")) || value.at("refQualifier")!=0 ||
        !value.contains("element") || !unsigned_integer(value.at("element")) || value.at("element")!=0 ||
        !value.contains("elementSpelling") || !value.at("elementSpelling").is_null() ||
        !value.contains("parameters") || !value.at("parameters").is_array() || !value.at("parameters").empty() ||
        !value.contains("parameterSpellings") || !value.at("parameterSpellings").is_array() || !value.at("parameterSpellings").empty() ||
        !value.contains("variadic") || !value.at("variadic").is_boolean() || value.at("variadic")!=false ||
        !value.contains("spelling") || !value.at("spelling").is_string() || value.at("spelling").get_ref<const string&>().empty() ||
        !value.contains("cppSpelling") || !value.at("cppSpelling").is_string() || value.at("cppSpelling").get_ref<const string&>().empty() ||
        !value.contains("typeAttributes") || !value.at("typeAttributes").is_object()) return std::nullopt;
    const auto& attrs=value.at("typeAttributes");
    // Current CXC FundamentalType's base standard enum prefix SignedChar
    // through NullptrT (0..19); target-specific/extension cases are separate.
    if(attrs.size()!=2 || !attrs.contains("fundamentalKind") || !unsigned_integer(attrs.at("fundamentalKind")) ||
       attrs.at("fundamentalKind")>19 || !attrs.contains("target") || !unsigned_integer(attrs.at("target")) || attrs.at("target")!=0)
        return std::nullopt;
    auto descriptor=value;
    descriptor.erase("reportTypeId");
    descriptor.erase("reportUnit");
    return descriptor;
}
std::optional<Json> agreed_fundamental_declaration(const std::vector<Json>& alternatives) {
    if(alternatives.size()<2) return std::nullopt;
    auto descriptor=fundamental_leaf_descriptor(alternatives.front());
    if(!descriptor) return std::nullopt;
    const auto& unit=alternatives.front().at("reportUnit");
    std::set<Json> identities;
    for(const auto& value:alternatives){
        auto candidate=fundamental_leaf_descriptor(value);
        if(!candidate || *candidate!=*descriptor || value.at("reportUnit")!=unit) return std::nullopt;
        identities.insert(Json{{"reportUnit",value.at("reportUnit")},{"reportTypeId",value.at("reportTypeId")}});
    }
    if(identities.size()<2) return std::nullopt;
    (*descriptor)["identityScope"]="fundamental-descriptor-agreement";
    (*descriptor)["reportIdentities"]=Json::array();
    for(const auto& identity:identities) (*descriptor)["reportIdentities"].push_back(identity);
    return descriptor;
}

} // namespace

Json native_snapshot_query(const Session& session, const Json& params) {
    if (!params.is_object() || !params.contains("textDocument") ||
        !params.at("textDocument").is_object() ||
        !params.at("textDocument").contains("uri") ||
        !params.at("textDocument").at("uri").is_string() ||
        params.at("textDocument").at("uri").get_ref<const string&>().empty() ||
        !params.contains("range") || !valid_range(params.at("range")))
        throw RpcFault(-32602, "A textDocument URI and valid range are required");

    const auto& document = params.at("textDocument");
    const string uri = document_uri_key(document.at("uri").get<string>());
    if (params.contains("snapshot") && !params.at("snapshot").is_null() &&
        !unsigned_integer(params.at("snapshot")))
        throw RpcFault(-32602, "Expected a nonnegative snapshot");
    const auto* open = editor_document(session.documents, uri);
    if (!open || !open->is_object())
        throw RpcFault(-32602, "The document is not open");
    if (!open->contains("text") || !open->at("text").is_string()) throw RpcFault(-32602, "The document has no current text");
    try {
        const auto& text = open->at("text").get_ref<const string&>();
        for (const char* edge : {"start", "end"}) {
            const auto& point = params.at("range").at(edge);
            if (offset_position(text, position_offset(text, point)) != point)
                throw RpcFault(-32602, "Snapshot query range is outside the current document or splits a UTF-16 scalar");
        }
    } catch (const RpcFault&) { throw; }
      catch (const std::exception&) { throw RpcFault(-32602, "Snapshot query range is outside the current document"); }
    auto stale = [&]() {
        Json result = result_for(session, uri, "staleSnapshot");
        if (params.contains("snapshot") && !params.at("snapshot").is_null())
            result["requestedSnapshot"] = params.at("snapshot");
        return result;
    };
    if (params.contains("snapshot") && !params.at("snapshot").is_null() &&
        params.at("snapshot").get<std::uint64_t>() != session.snapshot) return stale();
    if (document.contains("version")) {
        if (!document.at("version").is_number_integer() || document.at("version").is_boolean())
            throw RpcFault(-32602, "Expected an integer document version");
        if (!open->contains("version") || document.at("version") != open->at("version")) return stale();
    }
    const auto& facts = session.native_tsp ? session.provider_facts : session.facts;
    if (facts.is_null() || (facts.is_object() && facts.empty()))
        return result_for(session, uri, "typeAbsent");
    if (!snapshot_matches(facts, session.snapshot)) return stale();
    if (facts.contains("format") && !facts.at("format").is_null() &&
        facts.at("format") != "cx-editor-facts/1") return stale();
    const auto* fact_doc = facts.contains("documents") ? editor_document(facts.at("documents"), uri) : nullptr;
    if (!fact_doc || !fact_doc->is_object()) {
        if (open->value("edited", false)) return stale();
        return result_for(session, uri, "typeAbsent");
    }
    if (!snapshot_matches(*fact_doc, session.snapshot)) return stale();
    if (fact_doc->contains("version") && open->contains("version") &&
        fact_doc->at("version") != open->at("version")) return stale();
    if (fact_doc->contains("sourceText") && open->contains("text") &&
        fact_doc->at("sourceText") != open->at("text")) return stale();
    if (open->value("edited", false) &&
        !(fact_doc->contains("version") && open->contains("version") &&
          fact_doc->at("version") == open->at("version") &&
          fact_doc->contains("sourceText") && open->contains("text") &&
          fact_doc->at("sourceText") == open->at("text"))) return stale();

    Json result = result_for(session, uri, "typeAbsent");
    const Json& range = params.at("range");
    const bool exact_current_binding = fact_doc->contains("version") && open->contains("version") &&
        fact_doc->at("version").is_number_integer() && fact_doc->at("version") == open->at("version") &&
        fact_doc->contains("sourceText") && fact_doc->at("sourceText") == open->at("text");
    std::map<string, std::vector<Json>> native_by_role;
    std::set<string> ambiguous_roles;

    auto matches = [&](const Json& fact) {
        return fact.is_object() && fact.contains("range") && fact.at("range") == range;
    };
    auto copy_types = [&](const Json& fact) {
        for (const char* key : {"declaredType", "computedType", "expectedType"}) {
            if (result.at(key).is_null() && fact.contains(key) && !fact.at(key).is_null())
                result[key] = session.native_tsp ? fact.at(key) : python_type_record_response(session, uri, *fact_doc, fact.at(key));
        }
    };
    if (fact_doc->contains("nodes") && fact_doc->at("nodes").is_array()) {
        for (const auto& node : fact_doc->at("nodes")) {
            if (!matches(node)) continue;
            copy_types(node);
            if (node.contains("declarations") && node.at("declarations").is_array())
                for (const auto& declaration : node.at("declarations"))
                    result["declarations"].push_back(declaration);
        }
    }
    if (fact_doc->contains("types") && fact_doc->at("types").is_array()) {
        for (const auto& type : fact_doc->at("types")) {
            if (!matches(type)) continue;
            // These are the actual normalized CXC/native observations. Retain
            // their owning representation; no report-local IDs are invented.
            for (const char* key : {"declared", "computed", "expected"}) {
                const string destination = string(key) + "Type";
                if (exact_current_binding && type.contains(key) && explicit_cxc_type(type.at(key))) {
                    auto& alternatives=native_by_role[destination];
                    const auto& candidate=type.at(key);
                    if(std::find(alternatives.begin(),alternatives.end(),candidate)==alternatives.end())
                        alternatives.push_back(candidate);
                }
                if (result.at(destination).is_null() && type.contains(key) && !type.at(key).is_null())
                    result[destination] = session.native_tsp ? type.at(key) : python_type_record_response(session, uri, *fact_doc, type.at(key));
            }
        }
    }
    if (fact_doc->contains("declarations") && fact_doc->at("declarations").is_array()) {
        for (const auto& declaration : fact_doc->at("declarations")) {
            if (!matches(declaration)) continue;
            copy_types(declaration);
            result["declarations"].push_back(declaration);
        }
    }
    for(const auto& [role,alternatives]:native_by_role){
        if(alternatives.size()<2) continue;
        // The physical declared-range query is the only exception: never
        // assign a report-local graph ID to the agreed descriptor.
        if(role=="declaredType"){
            if(auto agreed=agreed_fundamental_declaration(alternatives)){
                result[role]=std::move(*agreed);
                continue;
            }
        }
        ambiguous_roles.insert(role);
    }
    if (!ambiguous_roles.empty()) {
        result["status"] = "typeAmbiguous";
        result["ambiguousTypes"] = Json::array();
        for (const char* field : {"declaredType", "computedType", "expectedType"}) {
            if (!ambiguous_roles.contains(field)) continue;
            result[field] = nullptr;
            result["ambiguousTypes"].push_back(field);
        }
        return result;
    }
    if (!result.at("declaredType").is_null() || !result.at("computedType").is_null() ||
        !result.at("expectedType").is_null()) result["status"] = "ok";
    return result;
}

} // namespace cx::editor
