// SPDX-License-Identifier: Apache-2.0
#include "editor_call_hierarchy.hpp"
#include "editor_current.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace cx::editor {
namespace {
constexpr std::size_t default_limit = 200;
constexpr std::size_t maximum_limit = 1000;
constexpr std::size_t site_limit = 1000;
constexpr const char* data_kind = "cx.callHierarchy/1";

const Json* member(const Json& obj, const char* key) {
    if (!obj.is_object()) return nullptr;
    const auto it = obj.find(key);
    return it == obj.end() ? nullptr : &*it;
}

bool natural(const Json& v) {
    if (v.is_boolean() || !v.is_number_integer()) return false;
    return v.is_number_unsigned() || v.get<std::int64_t>() >= 0;
}

bool string_field(const Json& obj, const char* key) {
    const auto* v = member(obj, key);
    return v && v->is_string() && !v->get_ref<const string&>().empty();
}

bool valid_position(const Json& p) {
    const auto* line = member(p, "line");
    const auto* character = member(p, "character");
    return line && character && natural(*line) && natural(*character) &&
           line->get<std::uint64_t>() <= 2147483647u &&
           character->get<std::uint64_t>() <= 2147483647u;
}

int compare(const Json& a, const Json& b) {
    for (const char* key : {"line", "character"}) {
        const auto x = a.at(key).get<std::uint64_t>();
        const auto y = b.at(key).get<std::uint64_t>();
        if (x < y) return -1;
        if (x > y) return 1;
    }
    return 0;
}

bool valid_range(const Json& r) {
    const auto* a = member(r, "start");
    const auto* b = member(r, "end");
    return a && b && valid_position(*a) && valid_position(*b) && compare(*a, *b) <= 0;
}

bool encloses(const Json& outer, const Json& inner) {
    return compare(outer.at("start"), inner.at("start")) <= 0 &&
           compare(inner.at("end"), outer.at("end")) <= 0;
}

bool contains_position(const Json& r, const Json& p) {
    return compare(r.at("start"), p) <= 0 && compare(p, r.at("end")) < 0;
}

bool in_document(const Json& doc, const Json& r) {
    if (!valid_range(r)) return false;
    const auto* text = member(doc, "text");
    if (!text || !text->is_string()) return false;
    try {
        const auto& source = text->get_ref<const string&>();
        const auto a = position_offset(source, r.at("start"));
        const auto b = position_offset(source, r.at("end"));
        // Some position converters clamp invalid coordinates. Require a round trip.
        return a <= b && b <= source.size() &&
               offset_position(source, a) == r.at("start") &&
               offset_position(source, b) == r.at("end");
    } catch (const std::exception&) {
        return false;
    }
}

bool callable(const Json& sym) {
    const auto* kind = member(sym, "kind");
    if (!kind || !natural(*kind)) return false;
    const auto k = kind->get<std::uint64_t>();
    return k == 6 || k == 9 || k == 12 || k == 25;
}

struct Symbol {
    string id;
    string uri;
    Json item;
    Json source_range;
    Json selection;
};

struct Edge {
    string caller;
    string callee;
    Json range;
};

struct Index {
    std::map<string, Symbol> symbols;
    std::set<string> ambiguous;
    std::vector<Edge> edges;
};

string output_uri(const Json& open, const string& fallback) {
    return string_field(open, "uri") ? open.at("uri").get<string>() : fallback;
}

std::optional<Json> mapped_range(const Session& session, const string& uri, const Json& range) {
    if (!session.local_provider) return std::optional<Json>(std::in_place, range);
    const auto mapped = cxlsp_location(session, Json{{"uri", uri}, {"range", range}});
    if (!mapped || !member(*mapped, "range") || !valid_range(mapped->at("range")) ||
        !string_field(*mapped, "uri")) return std::nullopt;
    // The item URI is the open document URI. Do not mix ranges from other files.
    if (document_uri_key(mapped->at("uri").get<string>()) != document_uri_key(uri))
        return std::nullopt;
    return std::optional<Json>(std::in_place, mapped->at("range"));
}

bool current_symbol_binding(const Json& sym, const Json& open, const string& uri) {
    if (!sym.is_object()) return false;
    if (sym.contains("uri") && (!sym.at("uri").is_string() ||
        document_uri_key(sym.at("uri").get<string>()) != document_uri_key(uri))) return false;
    if (sym.contains("version") && (!sym.at("version").is_number_integer() ||
        sym.at("version") != open.at("version"))) return false;
    return true;
}
void add_symbols(const Session& session, const Json& symbols, const Json& open,
                 const string& uri, Index& index) {
    if (!symbols.is_array()) return;
    for (const auto& sym : symbols) {
        if (!current_symbol_binding(sym, open, uri)) continue;
        const auto* range = member(sym, "range");
        const auto* selection = member(sym, "selectionRange");
        if (callable(sym) && string_field(sym, "symbolId") && string_field(sym, "name") &&
            range && selection && in_document(open, *range) && in_document(open, *selection) &&
            encloses(*range, *selection)) {
            const string id = sym.at("symbolId").get<string>();
            const auto full = mapped_range(session, uri, *range);
            const auto sel = mapped_range(session, uri, *selection);
            if (full && sel && encloses(*full, *sel)) {
                Json data{{"kind", data_kind}, {"snapshot", session.snapshot},
                          {"symbolId", id}, {"uri", uri}, {"version", open.at("version")}};
                Json item{{"name", sym.at("name")}, {"kind", sym.at("kind")},
                          {"uri", uri}, {"range", *full}, {"selectionRange", *sel},
                          {"data", std::move(data)}};
                if (string_field(sym, "detail")) item["detail"] = sym.at("detail");
                if (const auto* deprecated = member(sym, "deprecated"); deprecated &&
                    deprecated->is_boolean() && deprecated->get<bool>())
                    item["tags"] = Json::array({1}); // SymbolTag.Deprecated
                Symbol record{id, uri, std::move(item), *range, *selection};
                // try_emplace leaves record intact when the ID is already
                // indexed. Compare the full emitted item, not merely ranges.
                const auto [it, inserted] = index.symbols.try_emplace(id, std::move(record));
                if (!inserted && (it->second.uri != uri || it->second.source_range != *range ||
                                  it->second.selection != *selection ||
                                  it->second.item != record.item)) index.ambiguous.insert(id);
            }
        }
        if (const auto* children = member(sym, "children"))
            add_symbols(session, *children, open, uri, index);
    }
}

Index build_index(const Session& session) {
    Index index;
    const auto* docs = member(session.provider_facts, "documents");
    if (!docs || !docs->is_object()) return index;
    for (auto it = docs->begin(); it != docs->end(); ++it) {
        const auto* facts = current_editor_provider_document(session, it.key());
        const auto* open = editor_document(session.documents, it.key());
        if (!facts || !open || !member(*open, "version") || !natural(open->at("version"))) continue;
        if (const auto* symbols = member(*facts, "symbols"))
            add_symbols(session, *symbols, *open, output_uri(*open, it.key()), index);
    }
    for (const auto& id : index.ambiguous) index.symbols.erase(id);
    for (auto it = docs->begin(); it != docs->end(); ++it) {
        const auto* facts = current_editor_provider_document(session, it.key());
        const auto* open = editor_document(session.documents, it.key());
        const auto* calls = facts ? member(*facts, "calls") : nullptr;
        if (!open || !calls || !calls->is_array()) continue;
        const string uri = output_uri(*open, it.key());
        for (const auto& call : *calls) {
            if (!string_field(call, "callerId") || !string_field(call, "calleeId")) continue;
            const string caller = call.at("callerId").get<string>();
            const string callee = call.at("calleeId").get<string>();
            const auto a = index.symbols.find(caller);
            const auto b = index.symbols.find(callee);
            const auto* range = member(call, "range");
            if (a == index.symbols.end() || b == index.symbols.end() || a->second.uri != uri ||
                !range || !in_document(*open, *range) || !encloses(a->second.source_range, *range)) continue;
            if (const auto mapped = mapped_range(session, uri, *range))
                index.edges.push_back(Edge{caller, callee, *mapped});
        }
    }
    return index;
}

std::size_t read_limit(const Session& session, const Json& params) {
    const Json* limit = member(params, "limit");
    if (!limit) {
        const auto* limits = member(session.configuration, "limits");
        if (limits) limit = member(*limits, "callHierarchy");
    }
    if (!limit) return default_limit;
    if (!natural(*limit)) throw RpcFault(-32602, "limit must be a non-negative integer");
    return static_cast<std::size_t>((std::min)(limit->get<std::uint64_t>(),
                                                static_cast<std::uint64_t>(maximum_limit)));
}

Json prepare(const Session& session, const Json& params, std::size_t limit) {
    string uri;
    const auto& open = current_editor_document(session, params, uri);
    const auto* position = member(params, "position");
    if (!position || !valid_position(*position)) throw RpcFault(-32602, "Invalid position");
    const Json point{{"start", *position}, {"end", *position}};
    if (!in_document(open, point)) throw RpcFault(-32602, "Position is outside the document");
    Json result = Json::array();
    if (!limit || !current_editor_provider_document(session, uri)) return result;
    const Index index = build_index(session);
    for (const auto& [id, symbol] : index.symbols) {
        (void)id;
        if (document_uri_key(symbol.uri) != uri || !contains_position(symbol.selection, *position)) continue;
        result.push_back(symbol.item);
        if (result.size() >= limit) break;
    }
    return result;
}

const Symbol* resolve_item(const Session& session, const Json& params, const Index& index) {
    const auto* item = member(params, "item");
    const auto* data = item ? member(*item, "data") : nullptr;
    if (!item || !string_field(*item, "uri") || !data || !string_field(*data, "kind") ||
        !string_field(*data, "symbolId") || !string_field(*data, "uri") ||
        !member(*data, "snapshot") || !natural(data->at("snapshot")) ||
        !member(*data, "version") || !natural(data->at("version")) ||
        data->at("kind") != data_kind)
        throw RpcFault(-32602, "Invalid call hierarchy item data");
    if (data->at("snapshot") != session.snapshot) return nullptr;
    const auto it = index.symbols.find(data->at("symbolId").get<string>());
    if (it == index.symbols.end()) return nullptr;
    const auto& expected = it->second.item;
    if (document_uri_key(item->at("uri").get<string>()) != document_uri_key(it->second.uri) ||
        data->at("uri") != expected.at("data").at("uri") ||
        data->at("version") != expected.at("data").at("version")) return nullptr;
    return &it->second;
}

struct Group {
    const Symbol* symbol;
    std::set<string> seen;
    Json ranges = Json::array();
};

Json expand(const Session& session, const Json& params, std::size_t limit, bool incoming) {
    const Index index = build_index(session);
    const Symbol* selected = resolve_item(session, params, index);
    Json result = Json::array();
    if (!selected || !limit) return result;
    std::map<string, Group> groups;
    for (const auto& edge : index.edges) {
        if ((incoming ? edge.callee : edge.caller) != selected->id) continue;
        const string& other = incoming ? edge.caller : edge.callee;
        auto it = groups.find(other);
        if (it == groups.end()) {
            if (groups.size() >= limit) continue;
            it = groups.emplace(other, Group{&index.symbols.at(other), {}, Json::array()}).first;
        }
        auto& group = it->second;
        if (group.ranges.size() < site_limit && group.seen.insert(edge.range.dump()).second)
            group.ranges.push_back(edge.range);
    }
    for (auto& [id, group] : groups) {
        (void)id;
        // Navigation through explicit call sites follows document order,
        // independently of the provider's edge enumeration order.
        std::sort(group.ranges.begin(), group.ranges.end(), [](const Json& a, const Json& b) {
            const auto first = compare(a.at("start"), b.at("start"));
            return first != 0 ? first < 0 : compare(a.at("end"), b.at("end")) < 0;
        });
        Json entry{{incoming ? "from" : "to", group.symbol->item},
                   {"fromRanges", std::move(group.ranges)}};
        result.push_back(std::move(entry));
    }
    return result;
}
} // namespace

Json native_call_hierarchy(const Session& session, const string& method, const Json& params) {
    if (method != "textDocument/prepareCallHierarchy" && method != "callHierarchy/incomingCalls" &&
        method != "callHierarchy/outgoingCalls") throw RpcFault(-32601, "Unsupported call hierarchy method");
    if (!params.is_object()) throw RpcFault(-32602, "Expected call hierarchy parameters");
    const auto limit = read_limit(session, params);
    if (method == "textDocument/prepareCallHierarchy") return prepare(session, params, limit);
    return expand(session, params, limit, method == "callHierarchy/incomingCalls");
}
} // namespace cx::editor
