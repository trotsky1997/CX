// SPDX-License-Identifier: Apache-2.0
#include "editor_type_occurrences.hpp"

#include <set>

namespace cx::editor {
namespace {
[[noreturn]] void invalid(const string& message) { throw RpcFault(-32602, message); }
std::uint64_t integer(const Json& value, const char* field) {
    if (value.is_boolean() || (!value.is_number_integer() && !value.is_number_unsigned()))
        invalid(string("Invalid params: ") + field + " must be an integer");
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    const auto n = value.get<std::int64_t>();
    if (n < 0) invalid(string("Invalid params: ") + field + " must be non-negative");
    return static_cast<std::uint64_t>(n);
}
const Json* object_member(const Json& object, const char* key) {
    if (!object.is_object()) return nullptr;
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}
bool same_version(const Json& a, const Json& b) {
    return (a.is_number_integer() || a.is_number_unsigned()) && !a.is_boolean() && a == b;
}
} // namespace

Json native_type_occurrences(const Session& session, const Json& params) {
    if (!params.is_object()) invalid("Invalid params: expected object");
    const auto snap = params.find("snapshot");
    if (snap == params.end()) invalid("Invalid params: snapshot is required");
    const auto requested = integer(*snap, "snapshot");
    if (requested != session.snapshot)
        throw RpcFault(-32802, "Snapshot is stale", {{"requested", requested}, {"current", session.snapshot}});

    const auto unit_it = params.find("reportUnit");
    if (unit_it == params.end() || !unit_it->is_string() || unit_it->get_ref<const string&>().empty())
        invalid("Invalid params: reportUnit must be a non-empty string");
    const auto type_it = params.find("reportTypeId");
    if (type_it == params.end()) invalid("Invalid params: reportTypeId is required");
    const auto type_id = integer(*type_it, "reportTypeId");
    if (type_id == 0) invalid("Invalid params: reportTypeId must be positive");
    const auto report_unit = unit_it->get<string>();

    std::set<string> roles;
    if (const auto it = params.find("role"); it != params.end()) {
        if (!it->is_string()) invalid("Invalid params: role must be a string");
        roles.insert(it->get<string>());
    }
    if (const auto it = params.find("roles"); it != params.end()) {
        if (!it->is_array()) invalid("Invalid params: roles must be an array");
        for (const auto& role : *it) {
            if (!role.is_string()) invalid("Invalid params: roles entries must be strings");
            roles.insert(role.get<string>());
        }
    }
    for (const auto& role : roles)
        if (role != "computed" && role != "declared" && role != "expected")
            invalid("Invalid params: role must be computed, declared, or expected");
    string uri_filter;
    if (const auto it = params.find("uri"); it != params.end()) {
        if (!it->is_string()) invalid("Invalid params: uri must be a string");
        uri_filter = it->get<string>();
    }
    std::size_t limit = 100;
    if (const auto it = params.find("limit"); it != params.end()) {
        const auto n = integer(*it, "limit");
        if (n < 1 || n > 500) invalid("Invalid params: limit must be in 1..500");
        limit = static_cast<std::size_t>(n);
    }

    Json occurrences = Json::array();
    std::size_t total = 0;
    const auto docs = object_member(session.facts, "documents");
    if (docs && docs->is_object()) for (auto doc_it = docs->begin(); doc_it != docs->end(); ++doc_it) {
        const auto& uri = doc_it.key();
        if (!uri_filter.empty() && uri != uri_filter) continue;
        const auto& facts_doc = doc_it.value();
        if (!facts_doc.is_object() || !facts_doc.contains("version")) continue;
        const auto open_it = session.documents.find(uri);
        if (!session.documents.is_object() || open_it == session.documents.end() || !open_it->is_object() ||
            !open_it->contains("version") || !open_it->contains("text") || !open_it->at("text").is_string() ||
            !same_version(facts_doc.at("version"), open_it->at("version"))) continue;
        if (facts_doc.contains("sourceText") && facts_doc.at("sourceText") != open_it->at("text")) continue;
        const auto types = facts_doc.find("types");
        if (types == facts_doc.end() || !types->is_array()) continue;
        for (const auto& entry : *types) {
            if (!entry.is_object()) continue;
            const auto range = entry.find("range");
            if (range == entry.end()) continue;
            for (const char* role_name : {"computed", "declared", "expected"}) {
                const string role(role_name);
                if (!roles.empty() && !roles.contains(role)) continue;
                const auto value = entry.find(role_name);
                if (value == entry.end() || !value->is_object() || value->value("kind", string{}) != "cx.native-type/1" ||
                    value->value("provider", string{}) != "cxc" || value->value("origin", string{}) != "cxc.editor-facts.v1" ||
                    !value->contains("reportUnit") || !value->at("reportUnit").is_string() || value->at("reportUnit") != report_unit ||
                    !value->contains("reportTypeId") || value->at("reportTypeId") != *type_it) continue;
                // Reject malformed/out-of-buffer source coordinates before mapping.
                try {
                    const auto& text = open_it->at("text").get_ref<const string&>();
                    const auto begin = position_offset(text, range->at("start"));
                    const auto end = position_offset(text, range->at("end"));
                    if (begin > end) continue;
                } catch (const std::exception&) { continue; }
                auto mapped = cxlsp_location(session, {{"uri", uri}, {"range", *range}});
                if (!mapped) continue;
                if (total++ < limit) occurrences.push_back({{"uri", mapped->at("uri")}, {"range", mapped->at("range")},
                    {"role", role}, {"spelling", value->value("spelling", string{})}});
            }
        }
    }
    return {{"snapshot", session.snapshot}, {"scope", {{"kind", "cxc-report-local"}, {"reportUnit", report_unit}, {"reportTypeId", *type_it}}},
        {"occurrences", std::move(occurrences)}, {"total", total}, {"returned", std::min(total, limit)}, {"limit", limit}, {"truncated", total > limit}};
}
} // namespace cx::editor
