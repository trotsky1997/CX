// SPDX-License-Identifier: Apache-2.0
#include "editor_cpp2_type_occurrences.hpp"
#include "editor_cpp2_reverse_map.hpp"
#include "editor_current.hpp"

#include <algorithm>
#include <set>

namespace cx::editor {
namespace {

[[noreturn]] void invalid(const string& message) { throw RpcFault(-32602, message); }

std::uint64_t integer(const Json& value, const char* field) {
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    if (!value.is_number_integer() || value.is_boolean())
        invalid(string(field) + " must be a nonnegative integer");
    const auto n = value.get<std::int64_t>();
    if (n < 0) invalid(string(field) + " must be a nonnegative integer");
    return static_cast<std::uint64_t>(n);
}

bool mapping_role(const Session& session, const string& uri, const char* role) {
    const auto maps=session.provider_facts.find("sourceMaps");
    if(maps==session.provider_facts.end() || !maps->is_array()) return false;
    for(const auto& map:*maps)
        if(map.is_object() && map.contains(role) && map.at(role).is_string() &&
           document_uri_key(map.at(role).get<string>())==uri) return true;
    return false;
}

bool current_document(const Session& session, const string& uri) {
    const auto* open = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    return open && facts && open->is_object() && facts->is_object() &&
        open->contains("text") && open->at("text").is_string() &&
        open->contains("version") && facts->contains("version") &&
        facts->at("version") == open->at("version") &&
        facts->contains("sourceText") && facts->at("sourceText") == open->at("text") &&
        session.provider_facts.contains("snapshot") &&
        session.provider_facts.at("snapshot") == session.snapshot;
}

bool valid_range(const Json& source, const Json& range) {
    if (!source.is_string() || !range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    try {
        const auto& text = source.get_ref<const string&>();
        const auto begin = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        return begin < end && offset_position(text, begin) == range.at("start") &&
            offset_position(text, end) == range.at("end");
    } catch (const std::exception&) { return false; }
}

bool identity_matches(const Json& value, const string& unit, std::uint64_t id) {
    if (!value.is_object() || !value.contains("kind") || !value.contains("provider") ||
        !value.contains("origin") || !value.contains("reportUnit") || !value.contains("reportTypeId")) return false;
    if (value.at("kind") != "cx.native-type/1" || value.at("provider") != "cxc" ||
        value.at("origin") != "cxc.editor-facts.v1" || value.at("reportUnit") != unit) return false;
    const auto& type = value.at("reportTypeId");
    if (type.is_number_unsigned()) return type.get<std::uint64_t>() == id;
    return type.is_number_integer() && type.get<std::int64_t>() >= 0 &&
        static_cast<std::uint64_t>(type.get<std::int64_t>()) == id;
}

// Reverse-map only explicit original ranges and require an exact generated
// location match. A conflicting mapping never grants original provenance.
Json provenance(const Session& session, const string& generated_uri, const Json& range) {
    Json result = Json::array();
    const auto maps = session.provider_facts.find("sourceMaps");
    if (maps == session.provider_facts.end() || !maps->is_array()) return result;
    for (const auto& map : *maps) {
        if (!map.is_object() || !map.contains("originalUri") || !map.at("originalUri").is_string() ||
            !map.contains("generatedUri") || !map.at("generatedUri").is_string() ||
            !map.contains("originalRange") || !map.contains("generatedRange")) continue;
        if (document_uri_key(map.at("generatedUri").get<string>()) != generated_uri || map.at("generatedRange") != range) continue;
        const auto original = document_uri_key(map.at("originalUri").get<string>());
        const auto mapped = cpp2_reverse_map(session, original, map.at("originalRange"), session.snapshot);
        if (mapped.status != Cpp2ReverseMapStatus::current) continue;
        const Json target = {{"uri", generated_uri}, {"range", range}};
        if (std::find(mapped.locations.begin(), mapped.locations.end(), target) == mapped.locations.end()) continue;
        Json location = {{"uri", original}, {"range", map.at("originalRange")}};
        if (std::find(result.begin(), result.end(), location) == result.end()) result.push_back(std::move(location));
    }
    return result;
}
} // namespace

Json cpp2_type_occurrences(const Session& session, const Json& params) {
    if (!params.is_object()) invalid("Expected params object");
    if (!params.contains("snapshot")) invalid("snapshot is required");
    const auto snapshot = integer(params.at("snapshot"), "snapshot");
    if (snapshot != session.snapshot)
        throw RpcFault(-32802, "Snapshot is stale", {{"requested", snapshot}, {"current", session.snapshot}});
    if (!params.contains("reportUnit") || !params.at("reportUnit").is_string() ||
        params.at("reportUnit").get_ref<const string&>().empty()) invalid("reportUnit must be a nonempty string");
    if (!params.contains("reportTypeId")) invalid("reportTypeId is required");
    const auto id = integer(params.at("reportTypeId"), "reportTypeId");
    if (!id) invalid("reportTypeId must be positive");
    const auto unit = params.at("reportUnit").get<string>();
    std::set<string> roles;
    const auto add_role = [&](const Json& role) {
        if (!role.is_string()) invalid("role must be a string");
        const auto name = role.get<string>();
        if (name != "computed" && name != "declared" && name != "expected") invalid("Unknown type role");
        roles.insert(name);
    };
    if (params.contains("role")) add_role(params.at("role"));
    if (params.contains("roles")) {
        if (!params.at("roles").is_array()) invalid("roles must be an array");
        for (const auto& role : params.at("roles")) add_role(role);
    }
    string uri_filter;
    if (params.contains("uri")) {
        if (!params.at("uri").is_string()) invalid("uri must be a string");
        uri_filter = document_uri_key(params.at("uri").get<string>());
    }
    std::uint64_t limit = 100;
    if (params.contains("limit")) limit = integer(params.at("limit"), "limit");
    if (!limit || limit > 500) invalid("limit must be in 1..500");

    Json occurrences = Json::array(), limitations = Json::array();
    std::size_t total = 0;
    const auto docs = session.provider_facts.find("documents");
    if (docs != session.provider_facts.end() && docs->is_object()) {
        for (auto it = docs->begin(); it != docs->end(); ++it) {
            const auto uri = document_uri_key(it.key());
            const auto& doc = it.value();
            if (!doc.is_object() || !doc.contains("types") || !doc.at("types").is_array()) continue;
            bool stale_reported = false;
            for (const auto& entry : doc.at("types")) {
                if (!entry.is_object()) continue;
                for (const char* role : {"computed", "declared", "expected"}) {
                    if (!roles.empty() && !roles.contains(role)) continue;
                    if (!entry.contains(role) || !identity_matches(entry.at(role), unit, id)) continue;
                    if (!current_document(session, uri)) {
                        if (!stale_reported) {
                            limitations.push_back({{"uri", uri}, {"status", "stale"}, {"reason", "Document version or provider snapshot is stale"}});
                            stale_reported = true;
                        }
                        continue;
                    }
                    const auto* open = editor_document(session.documents, uri);
                    if (!entry.contains("range") || !valid_range(open->at("text"), entry.at("range"))) {
                        limitations.push_back({{"uri", uri}, {"status", "unsupported"}, {"reason", "Explicit nonempty source range required"}});
                        continue;
                    }
                    const auto& range = entry.at("range");
                    std::vector<Json> generated;
                    if (mapping_role(session, uri, "generatedUri")) {
                        generated.push_back({{"uri", uri}, {"range", range}});
                    } else if (mapping_role(session, uri, "originalUri")) {
                        const auto mapped = cpp2_reverse_map(session, uri, range, snapshot);
                        if (mapped.status != Cpp2ReverseMapStatus::current) {
                            const char* status = mapped.status == Cpp2ReverseMapStatus::stale ? "stale" :
                                mapped.status == Cpp2ReverseMapStatus::ambiguous ? "ambiguous" : "unsupported";
                            limitations.push_back({{"uri", uri}, {"range", range}, {"status", status}});
                            continue;
                        }
                        for (const auto& loc : mapped.locations)
                            generated.push_back(loc);
                    }
                    const auto& value = entry.at(role);
                    for (const auto& loc : generated) {
                        const auto gen_uri = loc.at("uri").get<string>();
                        if (!uri_filter.empty() && gen_uri != uri_filter) continue;
                        if (total++ >= limit) continue;
                        auto originals = provenance(session, gen_uri, loc.at("range"));
                        Json occurrence = {{"generated", loc}, {"originals", std::move(originals)},
                            {"role", role}, {"source", {{"uri", uri}, {"range", range}, {"version", open->at("version")}}}};
                        if (value.contains("spelling") && value.at("spelling").is_string()) occurrence["spelling"] = value.at("spelling");
                        occurrences.push_back(std::move(occurrence));
                    }
                }
            }
        }
    }
    return {{"snapshot", snapshot}, {"scope", {{"kind", "cxc-report-local"}, {"reportUnit", unit}, {"reportTypeId", id}}},
        {"occurrences", std::move(occurrences)}, {"limitations", std::move(limitations)}, {"total", total},
        {"returned", std::min<std::size_t>(total, static_cast<std::size_t>(limit))}, {"limit", limit},
        {"truncated", total > limit}, {"inferredBetweenEndpoints", false}};
}

} // namespace cx::editor
