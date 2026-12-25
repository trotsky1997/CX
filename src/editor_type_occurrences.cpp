// SPDX-License-Identifier: Apache-2.0
#include "editor_type_occurrences.hpp"
#include "editor_current.hpp"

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
        if (role != "computed" && role != "declared" && role != "expected" &&
            role != "callContext.returnType" && role != "callContext.parameters.type")
            invalid("Invalid params: unknown native type occurrence role");
    string uri_filter;
    if (const auto it = params.find("uri"); it != params.end()) {
        if (!it->is_string()) invalid("Invalid params: uri must be a string");
        uri_filter = document_uri_key(it->get<string>());
    }
    std::optional<std::pair<std::size_t, std::size_t>> source_bounds;
    if (params.contains("sourceRange")) {
        if (uri_filter.empty()) invalid("Invalid params: sourceRange requires a current source uri");
        const auto* doc = editor_document(session.documents, uri_filter);
        if (!doc || !doc->contains("text") || !doc->at("text").is_string())
            invalid("Invalid params: sourceRange source is not open");
        const auto& source = doc->at("text").get_ref<const string&>();
        const auto& range = params.at("sourceRange");
        try {
            const auto begin = position_offset(source, range.at("start"));
            const auto end = position_offset(source, range.at("end"));
            if (begin <= end && offset_position(source, begin) == range.at("start") &&
                offset_position(source, end) == range.at("end"))
                source_bounds = std::pair{begin, end};
        } catch (const std::exception&) {}
        if (!source_bounds) invalid("Invalid params: sourceRange must be an exact non-reversed range");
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
        const auto uri = document_uri_key(doc_it.key());
        if (!uri_filter.empty() && uri != uri_filter) continue;
        const auto& facts_doc = doc_it.value();
        if (!facts_doc.is_object() || !facts_doc.contains("version")) continue;
        const auto* open = editor_document(session.documents, uri);
        if (!open || !open->is_object() ||
            !open->contains("version") || !open->contains("text") || !open->at("text").is_string() ||
            !same_version(facts_doc.at("version"), open->at("version"))) continue;
        if (facts_doc.contains("sourceText") && facts_doc.at("sourceText") != open->at("text")) continue;
        const auto types = facts_doc.find("types");
        if (types == facts_doc.end() || !types->is_array()) continue;
        for (const auto& entry : *types) {
            if (!entry.is_object()) continue;
            if (entry.contains("uri") && (!entry.at("uri").is_string() ||
                document_uri_key(entry.at("uri").get<string>()) != uri)) continue;
            if (entry.contains("version") && !same_version(entry.at("version"), open->at("version"))) continue;
            const auto range = entry.find("range");
            if (range == entry.end()) continue;
            const auto emit = [&](const string& role, const Json& value, const Json* parameter_position = nullptr) {
                if (!value.is_object() || value.value("kind", string{}) != "cx.native-type/1" ||
                    value.value("provider", string{}) != "cxc" || value.value("origin", string{}) != "cxc.editor-facts.v1" ||
                    !value.contains("reportUnit") || !value.at("reportUnit").is_string() || value.at("reportUnit") != report_unit ||
                    !value.contains("reportTypeId") || !value.at("reportTypeId").is_number_integer() ||
                    value.at("reportTypeId") != *type_it) return;
                // Reject malformed/out-of-buffer source coordinates before mapping.
                try {
                    const auto& text = open->at("text").get_ref<const string&>();
                    const auto begin = position_offset(text, range->at("start"));
                    const auto end = position_offset(text, range->at("end"));
                    if (begin > end) return;
                    if (source_bounds) {
                        const auto [first, last] = *source_bounds;
                        const bool intersects = first == last ?
                            (begin == end ? first == begin : begin <= first && first < end) :
                            (begin == end ? first <= begin && begin < last : begin < last && first < end);
                        if (!intersects) return;
                    }
                } catch (const std::exception&) { return; }
                auto mapped = cxlsp_location(session, {{"uri", uri}, {"range", *range}});
                if (!mapped) return;
                if (total++ < limit) {
                    Json occurrence{{"uri", mapped->at("uri")}, {"range", mapped->at("range")},
                        {"role", role}, {"spelling", value.value("spelling", string{})}};
                    if (parameter_position) occurrence["parameterPosition"] = *parameter_position;
                    if (role == "expected" && value.contains("expectedContext") &&
                        value.at("expectedContext").is_string()) {
                        const auto* metadata = object_member(entry, "cx");
                        const auto& context = value.at("expectedContext");
                        if (metadata && metadata->is_object() &&
                            metadata->value("origin", string{}) == "cxc.editor-facts.v1" &&
                            metadata->value("observationKind", string{}) == "expression" &&
                            metadata->value("expectedContext", Json{}) == context &&
                            (context == "initializer" || context == "call-argument" ||
                             context == "return-value" || context == "conversion"))
                            occurrence["expectedContext"] = context;
                    }
                    occurrences.push_back(std::move(occurrence));
                }
            };
            for (const char* role_name : {"computed", "declared", "expected"}) {
                if (!roles.empty() && !roles.contains(role_name)) continue;
                const auto value = entry.find(role_name);
                if (value != entry.end()) emit(role_name, *value);
            }
            // These roles are opt-in. The range belongs to the call
            // observation, not a guessed argument/declaration occurrence.
            const auto* cx = object_member(entry, "cx");
            const auto* context = cx ? object_member(*cx, "callContext") : nullptr;
            if (!context || !context->is_object() ||
                context->value("reportUnit", Json{}) != report_unit) continue;
            if (roles.contains("callContext.returnType"))
                if (const auto* value = object_member(*context, "returnType"))
                    emit("callContext.returnType", *value);
            if (roles.contains("callContext.parameters.type"))
                if (const auto* parameters = object_member(*context, "parameters"); parameters && parameters->is_array())
                    for (const auto& parameter : *parameters) {
                        const auto* position = object_member(parameter, "position");
                        const auto* value = object_member(parameter, "type");
                        if (!position || !value || !position->is_number_integer() ||
                            (!position->is_number_unsigned() && position->get<std::int64_t>() < 0)) continue;
                        emit("callContext.parameters.type", *value, position);
                    }
        }
    }
    Json scope{{"kind", "cxc-report-local"}, {"reportUnit", report_unit}, {"reportTypeId", *type_it}};
    if (source_bounds) {
        scope["sourceUri"] = uri_filter;
        scope["sourceRange"] = params.at("sourceRange");
    }
    return {{"snapshot", session.snapshot}, {"scope", std::move(scope)},
        {"occurrences", std::move(occurrences)}, {"total", total}, {"returned", std::min(total, limit)}, {"limit", limit}, {"truncated", total > limit}};
}
} // namespace cx::editor
