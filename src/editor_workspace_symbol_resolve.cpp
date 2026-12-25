// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_symbol_resolve.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <functional>
#include <limits>
#include <vector>

namespace cx::editor {
namespace {
constexpr auto marker = "cxlsp-workspace-symbol";
bool natural(const Json& value) {
    return value.is_number_integer() && (value.is_number_unsigned() || value.get<std::int64_t>() >= 0);
}
bool exact_version(const Json& a, const Json& b) {
    const auto representable = [](const Json& value) {
        return value.is_number_integer() && (!value.is_number_unsigned() ||
            value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
    };
    return representable(a) && representable(b) && a.get<std::int64_t>() == b.get<std::int64_t>();
}
bool exact_snapshot(const Json& value, std::uint64_t snapshot) {
    return natural(value) && value.get<std::uint64_t>() == snapshot;
}
const Json* bound_workspace_symbol_facts(const Session& session, const string& uri) {
    const auto* document = editor_document(session.documents, uri);
    if (!document || !session.provider_facts.is_object() || !session.provider_facts.contains("snapshot") ||
        !exact_snapshot(session.provider_facts.at("snapshot"), session.snapshot)) return nullptr;
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != document->at("text") ||
        !facts->contains("version") || !exact_version(facts->at("version"), document->at("version"))) return nullptr;
    return facts;
}
Json identity(const Session& session, const Json& symbol) {
    if (symbol.contains("identity") && symbol.at("identity").is_object()) {
        const auto& id = symbol.at("identity");
        if (id.contains("provider") && id.at("provider").is_string() && !id.at("provider").get_ref<const string&>().empty() &&
            id.contains("id") && id.at("id").is_string() && !id.at("id").get_ref<const string&>().empty()) return id;
    }
    if (symbol.contains("symbolId") && symbol.at("symbolId").is_string() && !symbol.at("symbolId").get_ref<const string&>().empty())
        return {{"provider", session.provider_facts.value("provider", string{})}, {"id", symbol.at("symbolId")}};
    return nullptr;
}
bool current_symbol_binding(const Session& session, const string& uri, const Json& symbol) {
    const auto* document = editor_document(session.documents, uri);
    if (!document || !symbol.is_object()) return false;
    if (symbol.contains("uri") && (!symbol.at("uri").is_string() ||
        document_uri_key(symbol.at("uri").get<string>()) != document_uri_key(uri))) return false;
    if (symbol.contains("version") && (!exact_version(symbol.at("version"), document->at("version")))) return false;
    return true;
}
std::optional<Json> location(const Session& session, const string& uri, const Json& symbol) {
    const auto* document = editor_document(session.documents, uri);
    if (!document || !current_symbol_binding(session, uri, symbol) || !symbol.contains("range")) return std::nullopt;
    try {
        const auto& text = document->at("text").get_ref<const string&>();
        const auto& range = symbol.at("range");
        const auto begin = position_offset(text, range.at("start")), end = position_offset(text, range.at("end"));
        if (begin > end || offset_position(text, begin) != range.at("start") || offset_position(text, end) != range.at("end")) return std::nullopt;
        return cxlsp_location(session, {{"uri", uri}, {"range", range}});
    } catch (const std::exception&) { return std::nullopt; }
}
bool lazy_location_supported(const Session& session) {
    const auto workspace = session.client_capabilities.value("workspace", Json::object());
    if (!workspace.is_object()) return false;
    const auto symbol = workspace.value("symbol", Json::object());
    if (!symbol.is_object()) return false;
    const auto resolve = symbol.value("resolveSupport", Json::object());
    if (!resolve.is_object() || !resolve.contains("properties") || !resolve.at("properties").is_array()) return false;
    return std::find(resolve.at("properties").begin(), resolve.at("properties").end(), Json("location.range")) != resolve.at("properties").end();
}
struct Candidate { string uri; const Json* symbol; Json path; Json identity; Json location; };
std::vector<Candidate> candidates(const Session& session) {
    std::vector<Candidate> result;
    if (!session.provider_facts.contains("documents") || !session.provider_facts.at("documents").is_object()) return result;
    for (const auto& [name, ignored] : session.provider_facts.at("documents").items()) {
        (void)ignored;
        const auto uri = document_uri_key(name);
        const auto* facts = bound_workspace_symbol_facts(session, uri);
        if (!facts || !facts->contains("symbols")) continue;
        std::function<void(const Json&, Json)> collect = [&](const Json& symbols, Json prefix) {
            if (!symbols.is_array()) return;
            for (std::size_t i = 0; i < symbols.size(); ++i) {
                const auto& symbol = symbols[i]; if (!current_symbol_binding(session, uri, symbol)) continue;
                auto indexes = prefix; indexes.push_back(i);
                const auto id = identity(session, symbol);
                const auto where = location(session, uri, symbol);
                if (!id.is_null() && where) result.push_back({uri, &symbol, indexes, id, *where});
                if (symbol.contains("children")) collect(symbol.at("children"), std::move(indexes));
            }
        };
        collect(facts->at("symbols"), Json::array());
    }
    return result;
}
}
Json native_workspace_symbols(Session& session, const Json& params) {
    return bind_workspace_symbol_locations(session, lsp_features(session, "workspace/symbol", params));
}
Json bind_workspace_symbol_locations(Session& session, Json result) {
    const auto provided = candidates(session);
    const bool lazy = lazy_location_supported(session);
    for (auto& row : result) {
        if (!row.is_object() || !row.contains("location") || !row.at("location").is_object() || !row.at("location").contains("uri") || !row.at("location").contains("range")) continue;
        const auto& raw = row.at("location");
        const Candidate* match = nullptr;
        bool ambiguous = false;
        for (const auto& candidate : provided) {
            if (document_uri_key(raw.at("uri").get<string>()) != document_uri_key(candidate.uri) ||
                row.value("name", string{}) != candidate.symbol->value("name", string{}) ||
                raw.at("range") != candidate.symbol->at("range")) continue;
            if (match) { ambiguous = true; break; }
            match = &candidate;
        }
        if (!match || ambiguous) continue;
        const auto* document = editor_document(session.documents, match->uri);
        row["data"] = {{"provider", marker}, {"snapshot", session.snapshot}, {"uri", match->uri},
            {"version", document->at("version")}, {"identity", match->identity}, {"path", match->path}, {"kind", row.at("kind")}};
        row["location"] = match->location;
        if (lazy) row["location"].erase("range");
    }
    return result;
}
Json resolve_workspace_symbol(Session& session, const Json& item) {
    if (!item.is_object() || !item.contains("data") || !item.at("data").is_object()) throw RpcFault(-32602, "Workspace symbol has no resolution data");
    const auto& data = item.at("data");
    if (data.value("provider", string{}) != marker || !data.contains("snapshot") || !exact_snapshot(data.at("snapshot"), session.snapshot) ||
        !data.contains("uri") || !data.at("uri").is_string() || !data.contains("version") || !data.contains("identity") ||
        !data.contains("path") || !data.at("path").is_array() || data.at("path").empty() || data.at("path").size() > 32)
        throw RpcFault(-32802, "Workspace symbol resolution data is missing or stale");
    const auto uri = document_uri_key(data.at("uri").get<string>());
    const auto* open = editor_document(session.documents, uri);
    const auto* facts = bound_workspace_symbol_facts(session, uri);
    if (!open || !exact_version(open->at("version"), data.at("version")) || !facts || !facts->contains("symbols")) throw RpcFault(-32802, "Workspace symbol source binding is stale");
    const Json* list = &facts->at("symbols"); const Json* symbol = nullptr;
    for (std::size_t i = 0; i < data.at("path").size(); ++i) {
        const auto& number = data.at("path")[i];
        if (!natural(number) || !list->is_array() || number.get<std::uint64_t>() >= list->size()) throw RpcFault(-32802, "Workspace symbol declaration path is unavailable");
        symbol = &(*list)[number.get<std::size_t>()];
        if (!current_symbol_binding(session, uri, *symbol))
            throw RpcFault(-32802, "Workspace symbol declaration source binding is stale");
        if (i+1 != data.at("path").size()) {
            if (!symbol->is_object() || !symbol->contains("children")) throw RpcFault(-32802, "Workspace symbol declaration path is unavailable");
            list = &symbol->at("children");
        }
    }
    if (!symbol || !symbol->is_object() || identity(session, *symbol) != data.at("identity")) throw RpcFault(-32802, "Workspace symbol identity changed");
    if (item.value("name", string{}) != symbol->value("name", string{}) || !data.contains("kind") || !item.contains("kind") ||
        item.at("kind") != data.at("kind") || (symbol->contains("kind") && symbol->at("kind") != data.at("kind")))
        throw RpcFault(-32602, "Workspace symbol name or kind differs from its provider declaration");
    const auto where = location(session, uri, *symbol);
    if (!where) throw RpcFault(-32802, "Workspace symbol source location is unavailable");
    auto result = item; result["location"] = *where;
    return result;
}
}
