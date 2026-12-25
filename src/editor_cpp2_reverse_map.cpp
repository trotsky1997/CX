// SPDX-License-Identifier: Apache-2.0
#include "editor_cpp2_reverse_map.hpp"
#include "editor_current.hpp"
#include "pattern_consumers.hpp"
#include <algorithm>

namespace cx::editor {
namespace {

bool bound(const Session& session, const string& uri) {
    const auto* open = editor_document(session.documents, uri);
    const auto* facts = current_editor_provider_document(session, uri);
    return open && facts && open->contains("text") && open->at("text").is_string() &&
        open->contains("version") && facts->contains("sourceText") &&
        facts->at("sourceText") == open->at("text") &&
        session.provider_facts.contains("snapshot") &&
        session.provider_facts.at("snapshot") == session.snapshot;
}

bool valid_range(const Json& text, const Json& range) {
    if (!text.is_string() || !range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    try {
        const auto& source = text.get_ref<const string&>();
        const auto begin = position_offset(source, range.at("start"));
        const auto end = position_offset(source, range.at("end"));
        return begin <= end && offset_position(source, begin) == range.at("start") &&
            offset_position(source, end) == range.at("end");
    } catch (const std::exception&) { return false; }
}

bool valid_mapping(const Json& map) {
    return map.is_object() && map.contains("originalUri") && map.at("originalUri").is_string() &&
        map.contains("generatedUri") && map.at("generatedUri").is_string() &&
        map.contains("originalRange") && map.contains("generatedRange");
}

// Positions have already been checked against the corresponding buffer.
bool before(const Json& a, const Json& b) {
    const auto al = a.at("line").get<std::int64_t>(), bl = b.at("line").get<std::int64_t>();
    return al < bl || (al == bl && a.at("character").get<std::int64_t>() < b.at("character").get<std::int64_t>());
}

bool overlaps(const Json& a, const Json& b) {
    if (a == b) return true;
    return before(a.at("start"), b.at("end")) && before(b.at("start"), a.at("end"));
}
}

Cpp2ReverseMapResult cpp2_reverse_map(const Session& session, const string& original_uri,
                                      const Json& range, std::optional<std::uint64_t> snapshot) {
    Cpp2ReverseMapResult result;
    if ((snapshot && *snapshot != session.snapshot) || !bound(session, original_uri)) {
        result.status = Cpp2ReverseMapStatus::stale;
        return result;
    }
    const auto* original = editor_document(session.documents, original_uri);
    if (!valid_range(original->at("text"), range) || !session.provider_facts.contains("sourceMaps") ||
        !session.provider_facts.at("sourceMaps").is_array()) return result;

    const auto key = document_uri_key(original_uri);
    const auto& maps = session.provider_facts.at("sourceMaps");
    bool stale = false, ambiguous = false;
    std::vector<const Json*> current_maps;
    for (const auto& map : maps) {
        if (!valid_mapping(map)) continue;
        const auto from = document_uri_key(map.at("originalUri").get<string>());
        const auto to = document_uri_key(map.at("generatedUri").get<string>());
        const bool matches = from == key && map.at("originalRange") == range;
        if (!bound(session, from) || !bound(session, to)) {
            if (matches) stale = true;
            continue;
        }
        const auto* from_doc = editor_document(session.documents, from);
        const auto* to_doc = editor_document(session.documents, to);
        if (!valid_range(from_doc->at("text"), map.at("originalRange")) ||
            !valid_range(to_doc->at("text"), map.at("generatedRange"))) continue;
        current_maps.push_back(&map);
        if (matches) {
            Json location = {{"uri", to}, {"range", map.at("generatedRange")}};
            if (std::find(result.locations.begin(), result.locations.end(), location) == result.locations.end())
                result.locations.push_back(std::move(location));
        }
    }
    // Multiple explicit generated locations are observations. A conflict exists
    // when the same generated area claims a different original location.
    for (const auto& location : result.locations) {
        const auto uri = location.at("uri").get<string>();
        for (const auto* map : current_maps) {
            if (document_uri_key(map->at("generatedUri").get<string>()) != uri ||
                !overlaps(map->at("generatedRange"), location.at("range"))) continue;
            if (document_uri_key(map->at("originalUri").get<string>()) != key ||
                map->at("originalRange") != range || map->at("generatedRange") != location.at("range")) {
                ambiguous = true;
            }
        }
    }
    if (ambiguous) result.status = Cpp2ReverseMapStatus::ambiguous;
    else if (stale) result.status = Cpp2ReverseMapStatus::stale;
    else if (!result.locations.empty()) result.status = Cpp2ReverseMapStatus::current;
    return result;
}

Json cpp2_reverse_map_request(const Session& session, const Json& params) {
    string uri; current_editor_document(session, params, uri);
    if (!params.contains("range")) throw RpcFault(-32602, "Cpp2 generated-location query requires an explicit original range");
    std::optional<std::uint64_t> snapshot;
    if (params.contains("snapshot")) {
        if (!params.at("snapshot").is_number_integer() || (!params.at("snapshot").is_number_unsigned() && params.at("snapshot").get<std::int64_t>() < 0)) throw RpcFault(-32602, "snapshot must be nonnegative");
        snapshot = params.at("snapshot").get<std::uint64_t>();
    }
    const auto mapped = cpp2_reverse_map(session, uri, params.at("range"), snapshot);
    const auto status = mapped.status == Cpp2ReverseMapStatus::current ? "current" : mapped.status == Cpp2ReverseMapStatus::ambiguous ? "ambiguous" : mapped.status == Cpp2ReverseMapStatus::stale ? "stale" : "unsupported";
    return {{"snapshot", session.snapshot}, {"status", status}, {"locations", mapped.locations}, {"inferredBetweenEndpoints", false}};
}
std::optional<Json> cxlsp_location(const Session& session, const Json& location) {
    if (!location.is_object() || !location.contains("uri") || !location["uri"].is_string() || !location.contains("range")) return std::nullopt;
    auto canonical = location;
    canonical["uri"] = document_uri_key(location["uri"].get<string>());
    Json segments = Json::array();
    bool generated = false;
    if (session.provider_facts.contains("sourceMaps"))
        for (const auto& mapping : session.provider_facts["sourceMaps"])
            if (document_uri_key(mapping.value("generatedUri", string{})) == canonical["uri"].get<string>()) generated = true;
    if (session.facts.contains("sourceMaps")) {
        for (const auto& mapping : session.facts["sourceMaps"]) {
            const auto from = document_uri_key(mapping.value("generatedUri", string{}));
            if (from != canonical["uri"].get<string>()) continue;
            generated = true;
            segments.push_back({{"generated", {{"uri", from}, {"range", mapping["generatedRange"]}}},
                {"original", {{"uri", document_uri_key(mapping["originalUri"].get<string>())}, {"range", mapping["originalRange"]}}},
                {"kind", "exact"}});
        }
    }
    if (!generated) return canonical;
    const auto mapped = cpp2_editor_location({{"provider", "cxlsp"}, {"segments", segments}}, canonical);
    if (!mapped.value("mapped", false)) return std::nullopt;
    return std::optional<Json>(std::in_place, mapped["location"]);
}

} // namespace cx::editor
