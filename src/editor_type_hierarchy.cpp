// SPDX-License-Identifier: Apache-2.0
#include "editor_type_hierarchy.hpp"
#include "editor_current.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <map>
#include <string>
#include <vector>

namespace cx::editor {
namespace {

[[noreturn]] void invalid(const string& message) {
    throw RpcFault(-32602, message);
}

bool integer_value(const Json& value) {
    return !value.is_boolean() && (value.is_number_integer() || value.is_number_unsigned());
}

bool valid_position(const Json& value) {
    if (!value.is_object() || !value.contains("line") || !value.contains("character")) return false;
    return integer_value(value["line"]) && integer_value(value["character"]) &&
           value["line"].get<std::int64_t>() >= 0 && value["character"].get<std::int64_t>() >= 0;
}

bool valid_range(const Json& value) {
    if (!value.is_object() || !value.contains("start") || !value.contains("end") ||
        !valid_position(value["start"]) || !valid_position(value["end"])) return false;
    const auto& a = value["start"];
    const auto& b = value["end"];
    return a["line"].get<std::int64_t>() < b["line"].get<std::int64_t>() ||
           (a["line"] == b["line"] && a["character"].get<std::int64_t>() <= b["character"].get<std::int64_t>());
}

bool contains_position(const Json& range, const Json& pos) {
    const auto& a = range["start"];
    const auto& b = range["end"];
    const auto before = [](const Json& x, const Json& y) {
        return x["line"].get<std::int64_t>() < y["line"].get<std::int64_t>() ||
               (x["line"] == y["line"] && x["character"].get<std::int64_t>() <= y["character"].get<std::int64_t>());
    };
    // A provider can report an exact location point without a declaration
    // extent. Keep the point selectable only at that exact coordinate.
    if (a == b) return pos == a;
    return before(a, pos) && before(pos, b) && pos != b;
}

const Json* member(const Json& obj, const char* key) {
    if (!obj.is_object()) return nullptr;
    const auto it = obj.find(key);
    return it == obj.end() ? nullptr : &*it;
}

string identity(const Json& type) {
    for (const char* field : {"identity", "typeId", "id", "usr"}) {
        const auto* v = member(type, field);
        if (v && ((v->is_string() && !v->get_ref<const string&>().empty()) || integer_value(*v)))
            return string(field) + ":" + v->dump();
    }
    return {};
}

bool current_document(const Session& session, const string& uri, const Json*& open, const Json*& facts) {
    open = editor_document(session.documents, uri);
    facts = current_editor_provider_document(session, uri);
    return open && facts && open->is_object() && open->contains("text") && open->at("text").is_string();
}

bool displayable_type(const Json& entry) {
    return entry.is_object() && entry.contains("name") && entry["name"].is_string() &&
           !entry["name"].get_ref<const string&>().empty() &&
           (!entry.contains("kind") || integer_value(entry["kind"]));
}

struct TypeRef {
    string uri;
    const Json* document = nullptr;
    const Json* entry = nullptr;
    string id;
    Json location;
};

bool encloses_range(const Json& outer, const Json& inner) {
    if (!valid_range(outer) || !valid_range(inner)) return false;
    const auto key = [](const Json& p) { return std::pair{p.at("line").get<std::int64_t>(), p.at("character").get<std::int64_t>()}; };
    return key(outer.at("start")) <= key(inner.at("start")) && key(inner.at("end")) <= key(outer.at("end"));
}

bool type_location(const Session& session, const string& uri, const Json& entry, Json& out) {
    const Json* range = member(entry, "range");
    if (!range || !valid_range(*range)) return false;
    const Json* open = nullptr;
    const Json* facts = nullptr;
    if (!current_document(session, uri, open, facts)) return false;
    if (const auto* bound_uri = member(entry, "uri"); bound_uri &&
        (!bound_uri->is_string() || document_uri_key(bound_uri->get<string>()) != document_uri_key(uri))) return false;
    if (const auto* version = member(entry, "version"); version &&
        (!version->is_number_integer() || !open->at("version").is_number_integer() ||
         *version != open->at("version"))) return false;
    const auto* selection = member(entry, "selectionRange");
    if (selection && !encloses_range(*range, *selection)) return false;
    try {
        const auto& text = open->at("text").get_ref<const string&>();
        const auto begin = position_offset(text, (*range)["start"]);
        const auto end = position_offset(text, (*range)["end"]);
        if (begin > end || end > text.size() || offset_position(text, begin) != (*range)["start"] ||
            offset_position(text, end) != (*range)["end"]) return false;
        if (selection) for (const char* boundary : {"start", "end"}) {
            const auto& point = selection->at(boundary);
            if (offset_position(text, position_offset(text, point)) != point) return false;
        }
    } catch (const std::exception&) { return false; }
    auto mapped = cxlsp_location(session, Json{{"uri", uri}, {"range", *range}});
    if (!mapped) return false;
    out = *mapped;
    out["selectionRange"] = mapped->at("range");
    if (selection) {
        const auto mapped_selection = cxlsp_location(session, Json{{"uri", uri}, {"range", *selection}});
        if (!mapped_selection || document_uri_key(mapped_selection->at("uri").get<string>()) != document_uri_key(mapped->at("uri").get<string>()) ||
            !encloses_range(mapped->at("range"), mapped_selection->at("range"))) return false;
        out["selectionRange"] = mapped_selection->at("range");
    }
    return true;
}

std::vector<TypeRef> collect_types(const Session& session) {
    std::vector<TypeRef> result;
    if (!session.provider_facts.is_object() || !session.provider_facts.contains("documents") ||
        !session.provider_facts["documents"].is_object()) return result;
    for (auto it = session.provider_facts["documents"].begin(); it != session.provider_facts["documents"].end(); ++it) {
        const string uri = it.key();
        const Json* open = nullptr;
        const Json* facts = nullptr;
        if (!current_document(session, uri, open, facts)) continue;
        const Json* types = member(*facts, "types");
        if (!types || !types->is_array()) continue;
        for (const auto& entry : *types) {
            if (!displayable_type(entry)) continue;
            const string id = identity(entry);
            Json location;
            if (id.empty() || !type_location(session, uri, entry, location)) continue;
            result.push_back(TypeRef{uri, facts, &entry, id, std::move(location)});
        }
    }
    return result;
}

bool explicit_identity(const Json& value, string& out) {
    if (value.is_string() && !value.get_ref<const string&>().empty()) {
        out = "identity:" + value.dump();
        return true;
    }
    if (integer_value(value)) {
        out = "typeId:" + value.dump();
        return true;
    }
    if (!value.is_object()) return false;
    out = identity(value);
    return !out.empty();
}

// Inheritance is explicit provider evidence. Accept identity references as
// scalar IDs or objects carrying one of the supported identity fields.
std::vector<string> bases(const Json& entry) {
    std::vector<string> result;
    for (const char* field : {"supertypes", "superTypes", "baseTypes"}) {
        const Json* refs = member(entry, field);
        if (!refs) continue;
        auto add = [&](const Json& ref) {
            string id;
            if (explicit_identity(ref, id)) result.push_back(std::move(id));
        };
        if (refs->is_array()) for (const auto& ref : *refs) add(ref);
        else add(*refs);
    }
    return result;
}

Json hierarchy_item(const Session& session, const TypeRef& type) {
    const Json& entry = *type.entry;
    Json item{{"name", entry.value("name", string{})},
              {"kind", entry.value("kind", 5)},
              {"uri", type.location["uri"]},
              {"range", type.location["range"]},
              {"selectionRange", type.location["selectionRange"]},
              {"data", Json{{"snapshot", session.snapshot}, {"identity", type.id}, {"uri", type.uri}}}};
    if (entry.contains("detail") && entry["detail"].is_string()) item["detail"] = entry["detail"];
    if (const auto* deprecated = member(entry, "deprecated"); deprecated &&
        deprecated->is_boolean() && deprecated->get<bool>())
        item["tags"] = Json::array({1}); // SymbolTag.Deprecated
    return item;
}

TypeRef* resolve_exact(std::vector<TypeRef>& types, const string& id, const string& uri = {}) {
    TypeRef* found = nullptr;
    for (auto& type : types) {
        if (type.id != id || (!uri.empty() && document_uri_key(type.uri) != document_uri_key(uri))) continue;
        if (found) {
            // prepare() already collapses repeated identical observations.
            // Continue resolving only if the entire producer record and
            // mapped location agree; a conflicting duplicate stays ambiguous.
            if (document_uri_key(found->uri) == document_uri_key(type.uri) &&
                *found->entry == *type.entry && found->location == type.location)
                continue;
            return nullptr;
        }
        found = &type;
    }
    return found;
}

Json prepare(Session& session, const Json& params) {
    string uri;
    const Json& doc = current_editor_document(session, params, uri);
    const Json* facts = current_editor_provider_document(session, uri);
    if (!facts) return Json::array();
    if (!params.is_object() || !params.contains("position") || !valid_position(params["position"]))
        invalid("Invalid params: missing or invalid position");
    const auto types = member(*facts, "types");
    if (!types || !types->is_array()) return Json::array();
    const auto& text = doc.at("text").get_ref<const string&>();
    std::vector<const Json*> matches;
    for (const auto& entry : *types) {
        if (!displayable_type(entry) || identity(entry).empty()) continue;
        const Json* range = member(entry, "range");
        if (!range || !valid_range(*range)) continue;
        try {
            if (position_offset(text, (*range)["end"]) > text.size()) continue;
        } catch (const std::exception&) { continue; }
        if (contains_position(*range, params["position"])) matches.push_back(&entry);
    }
    if (matches.empty()) return Json::array();
    // Duplicate facts at the same location and identity collapse; distinct
    // identities at the cursor remain separate to preserve overloads.
    Json out = Json::array();
    std::set<string> seen;
    for (const Json* entry : matches) {
        Json loc;
        if (!type_location(session, uri, *entry, loc)) continue;
        const string key = identity(*entry) + "|" + loc.dump();
        if (!seen.insert(key).second) continue;
        TypeRef ref{uri, facts, entry, identity(*entry), std::move(loc)};
        out.push_back(hierarchy_item(session, ref));
    }
    return out;
}

Json related(Session& session, const Json& params, bool want_subtypes) {
    if (!params.is_object() || !params.contains("item") || !params["item"].is_object())
        invalid("Invalid params: item is required");
    const Json& item = params["item"];
    const Json* data = member(item, "data");
    if (!data || !data->is_object() || !data->contains("snapshot") || !integer_value((*data)["snapshot"]))
        throw RpcFault(-32802, "Type hierarchy item has no valid snapshot data");
    const auto requested = (*data)["snapshot"].get<std::uint64_t>();
    if (requested != session.snapshot)
        throw RpcFault(-32802, "Type hierarchy item snapshot is stale", {{"requested", requested}, {"current", session.snapshot}});
    const Json* raw_id = member(*data, "identity");
    const Json* raw_uri = member(*data, "uri");
    if (!raw_id || !raw_id->is_string() || !raw_uri || !raw_uri->is_string())
        throw RpcFault(-32802, "Type hierarchy item data is invalid");
    auto types = collect_types(session);
    TypeRef* selected = resolve_exact(types, raw_id->get<string>(), raw_uri->get<string>());
    if (!selected) return Json::array();
    // A related item must itself be resolvable in the next hierarchy query.
    // Keep exact equal duplicates, but omit a conflicting observation of the
    // same provider identity in the same source document.
    using IdentityKey = std::pair<string, string>;
    std::map<IdentityKey, const TypeRef*> first;
    std::set<IdentityKey> ambiguous;
    for (const auto& candidate : types) {
        const IdentityKey key{candidate.id, document_uri_key(candidate.uri)};
        const auto [it, inserted] = first.emplace(key, &candidate);
        if (!inserted && (*it->second->entry != *candidate.entry ||
                          it->second->location != candidate.location))
            ambiguous.insert(key);
    }
    Json out = Json::array();
    std::set<string> seen;
    for (auto& candidate : types) {
        if (ambiguous.contains({candidate.id, document_uri_key(candidate.uri)})) continue;
        bool related = false;
        if (want_subtypes) {
            const auto parent_ids = bases(*candidate.entry);
            related = std::find(parent_ids.begin(), parent_ids.end(), selected->id) != parent_ids.end();
        } else {
            const auto parent_ids = bases(*selected->entry);
            related = std::find(parent_ids.begin(), parent_ids.end(), candidate.id) != parent_ids.end();
        }
        if (!related) continue;
        const string key = candidate.id + "|" + candidate.location.dump();
        if (!seen.insert(key).second) continue;
        out.push_back(hierarchy_item(session, candidate));
    }
    return out;
}

} // namespace

Json lsp_type_hierarchy(Session& session, const string& method, const Json& params) {
    if (method == "textDocument/prepareTypeHierarchy") return prepare(session, params);
    if (method == "typeHierarchy/supertypes") return related(session, params, false);
    if (method == "typeHierarchy/subtypes") return related(session, params, true);
    throw RpcFault(-32601, "Unsupported type hierarchy method: " + method);
}

} // namespace cx::editor
