// SPDX-License-Identifier: Apache-2.0
#include "editor_implementation_targets.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <limits>
#include <tuple>
#include <vector>

namespace cx::editor {
namespace {
bool valid_method(const string& method) {
    return method == "implementation" || method == "typeDefinition";
}

bool read_identity(const Json& value, NavigationIdentity& out) {
    if (!value.is_object()) return false;
    for (const char* key : {"provider", "kind", "id"})
        if (!value.contains(key) || !value.at(key).is_string() ||
            value.at(key).get<string>().empty()) return false;
    out = {value.at("provider").get<string>(), value.at("kind").get<string>(),
           value.at("id").get<string>()};
    return out.kind == "entity" || out.kind == "declaration" || out.kind == "type";
}

const Json* array_field(const Json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || !obj.at(key).is_array()) return nullptr;
    return &obj.at(key);
}

bool read_uri(const Json& obj, string& uri) {
    if (!obj.is_object() || !obj.contains("uri") || !obj.at("uri").is_string()) return false;
    uri = document_uri_key(obj.at("uri").get<string>());
    return !uri.empty();
}

bool exact_version(const Json& a, const Json& b) {
    const auto representable = [](const Json& v) {
        return v.is_number_integer() && (!v.is_number_unsigned() ||
            v.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    };
    return representable(a) && representable(b) && a.get<std::int64_t>() == b.get<std::int64_t>();
}

bool exact_snapshot(const Json& value, std::uint64_t snapshot) {
    return value.is_number_integer() &&
        (value.is_number_unsigned() || value.get<std::int64_t>() >= 0) &&
        value.get<std::uint64_t>() == snapshot;
}

const Json* bound_document(const Json& documents, const Json& navigation, const string& uri) {
    const auto* doc = editor_document(documents, uri);
    if (!doc || !doc->is_object() || !doc->contains("text") ||
        !doc->at("text").is_string() || !doc->contains("version") ||
        !navigation.is_object() || !navigation.contains("documents")) return nullptr;
    const auto* binding = editor_document(navigation.at("documents"), uri);
    if (!binding || !binding->is_object() || !binding->contains("version") ||
        !binding->contains("sourceText") || !exact_version(binding->at("version"), doc->at("version")) ||
        binding->at("sourceText") != doc->at("text")) return nullptr;
    return doc;
}

bool valid_position(const Json& pos) {
    if (!pos.is_object()) return false;
    for (const char* key : {"line", "character"}) {
        if (!pos.contains(key) || !pos.at(key).is_number_integer()) return false;
        try {
            auto n = pos.at(key).get<std::int64_t>();
            if (n < 0 || n > 2147483647) return false;
        } catch (const std::exception&) { return false; }
    }
    return true;
}

// Round trips reject clamped positions and positions inside surrogate pairs.
bool source_offset(const string& text, const Json& pos, std::size_t& offset) {
    if (!valid_position(pos)) return false;
    try {
        offset = position_offset(text, pos);
        if (offset > text.size()) return false;
        const Json back = offset_position(text, offset);
        return back.at("line") == pos.at("line") && back.at("character") == pos.at("character");
    } catch (const std::exception&) { return false; }
}

bool source_range(const Json& entry, const string& text, std::size_t& start, std::size_t& end) {
    if (!entry.is_object() || !entry.contains("range")) return false;
    const auto& range = entry.at("range");
    return range.is_object() && range.contains("start") && range.contains("end") &&
        source_offset(text, range.at("start"), start) &&
        source_offset(text, range.at("end"), end) && start <= end;
}
} // namespace

NavigationTargets resolve_navigation_targets(const Json& documents,
    const Json& navigation, std::uint64_t snapshot, const string& uri,
    const Json& position, const string& method) {
    NavigationTargets result;
    if (!valid_method(method) || !navigation.is_object() ||
        !navigation.contains("snapshot") || !exact_snapshot(navigation.at("snapshot"), snapshot)) return result;
    const auto* occurrences = array_field(navigation, "occurrences");
    const auto* relations = array_field(navigation, "relations");
    const auto* targets = array_field(navigation, "targets");
    const auto key = document_uri_key(uri);
    const auto* document = bound_document(documents, navigation, key);
    if (!document || !occurrences || !relations || !targets) return result;
    const string text = document->at("text").get<string>();
    std::size_t cursor;
    if (!source_offset(text, position, cursor)) return result;

    // Ambiguous overlapping occurrences cannot safely identify a source.
    std::optional<NavigationIdentity> source;
    for (const auto& occurrence : *occurrences) {
        string occurrence_uri;
        std::size_t start, end;
        NavigationIdentity identity;
        if (!read_uri(occurrence, occurrence_uri) || occurrence_uri != key ||
            !source_range(occurrence, text, start, end) ||
            (start == end ? cursor != start : cursor < start || cursor >= end) ||
            !occurrence.contains("identity") || !read_identity(occurrence.at("identity"), identity)) continue;
        if (source && !(*source == identity)) return result;
        source = std::move(identity);
    }
    if (!source) return result;

    const Json* relation = nullptr;
    for (const auto& candidate : *relations) {
        NavigationIdentity identity;
        if (!candidate.is_object() || !candidate.contains("source") ||
            !read_identity(candidate.at("source"), identity) || !(identity == *source) ||
            !candidate.contains("method") || candidate.at("method") != method) continue;
        if (relation) {
            // Exact duplicate reports do not add another semantic relation.
            // Conflicting records remain unavailable rather than merged.
            if (*relation == candidate) continue;
            return result;
        }
        relation = &candidate;
    }
    if (!relation) return result;
    const auto* ids = array_field(*relation, "targets");
    if (!ids) return result;
    result.complete = relation->contains("complete") && relation->at("complete") == true;
    std::vector<NavigationIdentity> seen_ids;
    bool all_links = true;
    for (const auto& id : *ids) {
        NavigationIdentity identity;
        if (!read_identity(id, identity)) { result.complete = false; continue; }
        if (std::find(seen_ids.begin(), seen_ids.end(), identity) != seen_ids.end()) continue;
        seen_ids.push_back(identity);
        bool found = false;
        for (const auto& target : *targets) {
            NavigationIdentity target_id;
            if (!target.is_object() || !target.contains("identity") ||
                !read_identity(target.at("identity"), target_id) || !(target_id == identity)) continue;
            string target_uri;
            if (!read_uri(target, target_uri)) { result.complete = false; continue; }
            const auto* target_doc = bound_document(documents, navigation, target_uri);
            std::size_t start, end;
            if (!target_doc || !source_range(target, target_doc->at("text").get<string>(), start, end)) {
                result.complete = false;
                continue;
            }
            found = true;
            Json location = {{"uri", target_uri}, {"range", target.at("range")}};
            const auto duplicate = std::find(result.locations.begin(), result.locations.end(), location);
            const auto index = static_cast<std::size_t>(std::distance(result.locations.begin(), duplicate));
            const bool new_location = duplicate == result.locations.end();
            if (new_location) result.locations.push_back(std::move(location));
            Json link;
            std::size_t selection_start, selection_end;
            if (target.contains("selectionRange") &&
                source_range(Json{{"range", target.at("selectionRange")}}, target_doc->at("text").get<string>(),
                             selection_start, selection_end) &&
                start <= selection_start && selection_end <= end) {
                link = {{"targetUri", target_uri}, {"targetRange", target.at("range")},
                        {"targetSelectionRange", target.at("selectionRange")}};
            }
            if (link.is_null()) all_links = false;
            if (new_location) result.links.push_back(link);
            else if (result.links.at(index) != link) all_links = false;
        }
        if (!found) result.complete = false;
    }
    if (!all_links) result.links = Json::array();
    return result;
}

Json lsp_implementation_targets(Session& session, const string& method, const Json& params) {
    string operation;
    if (method == "textDocument/implementation") operation = "implementation";
    else if (method == "textDocument/typeDefinition") operation = "typeDefinition";
    else throw RpcFault(-32601, "Unknown navigation method");
    string uri;
    const auto& document = current_editor_document(session, params, uri);
    if (params.at("textDocument").contains("version") &&
        !exact_version(params.at("textDocument").at("version"), document.at("version")))
        throw RpcFault(-32802, "The requested document version is stale");
    if (!params.contains("position") || !valid_position(params.at("position")))
        throw RpcFault(-32602, "A valid position is required");
    Json navigation;
    if (session.provider_facts.is_object() && session.provider_facts.contains("implementationNavigation"))
        navigation = session.provider_facts.at("implementationNavigation");
    auto result = resolve_navigation_targets(session.documents, navigation, session.snapshot,
                                              uri, params.at("position"), operation);
    if (!result.complete && result.locations.empty())
        throw RpcFault(-32803, "Current compiler navigation facts are unavailable");
    const auto& capabilities = session.client_capabilities;
    const auto document_caps = capabilities.is_object() ? capabilities.find("textDocument") : capabilities.end();
    if (!result.links.empty() && document_caps != capabilities.end() && document_caps->is_object()) {
        const auto kind = document_caps->find(operation);
        if (kind != document_caps->end() && kind->is_object() && kind->value("linkSupport", Json(false)) == true)
            return result.links;
    }
    return result.locations;
}
} // namespace cx::editor
