// SPDX-License-Identifier: Apache-2.0
#include "editor_code_lens.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <set>
#include <vector>

namespace cx::editor {
namespace {
bool current(const Json& document, const Json& facts) {
    return document.is_object() && facts.is_object() && document.contains("version") &&
        document["version"].is_number_integer() && facts.contains("version") &&
        facts["version"].is_number_integer() && document["version"] == facts["version"] &&
        (!facts.contains("sourceText") || facts["sourceText"] == document.value("text", Json{})) &&
        (!facts.contains("text") || facts["text"] == document.value("text", Json{}));
}
string uri_of(const Json& document) { return document.value("uri", string{}); }
Json prepare_code_lenses_scoped(const Json& document, const Json& facts,
                                std::size_t limit, const Session* session);

bool reference_binding(const Json& reference, const Json& document, const string& uri,
                       const Session* session) {
    if (!reference.is_object() || !reference.contains("uri") || !reference.at("uri").is_string() ||
        !reference.contains("range")) return false;
    if (!reference.contains("version")) return true;
    const auto& version = reference.at("version");
    if (!version.is_number_integer()) return false;
    const auto target = document_uri_key(reference.at("uri").get<string>());
    const Json* bound = nullptr;
    if (!uri.empty() && target == document_uri_key(uri)) bound = &document;
    else if (session) bound = editor_document(session->documents, target);
    else return true; // Standalone prepare has no other open documents.
    return bound && bound->contains("version") && bound->at("version").is_number_integer() &&
           bound->at("version") == version;
}
bool current_symbol(const Json& symbol, const Json& document, const string& uri) {
    if (!symbol.is_object()) return false;
    if (symbol.contains("uri") && (!symbol.at("uri").is_string() || uri.empty() ||
        document_uri_key(symbol.at("uri").get<string>()) != document_uri_key(uri))) return false;
    if (symbol.contains("version") && (!symbol.at("version").is_number_integer() ||
        symbol.at("version") != document.at("version"))) return false;
    return true;
}
std::optional<std::pair<std::size_t,std::size_t>> offsets(const Json& document, const Json& range) {
    try {
        const auto& text = document.at("text").get_ref<const string&>();
        const auto first = position_offset(text, range.at("start")), last = position_offset(text, range.at("end"));
        if (first <= last) return std::pair{first,last};
    } catch (const std::exception&) {}
    return std::nullopt;
}
Json distinct_locations(const Json& references) {
    Json result = Json::array();
    std::set<string> seen;
    for (const auto& reference : references) {
        if (reference.is_object() && reference.contains("uri") &&
            reference.at("uri").is_string() && reference.contains("range")) {
            auto uri = reference.at("uri").get<string>();
            try { uri = document_uri_key(uri); }
            catch (const std::exception&) { /* retain the supplied spelling */ }
            if (!seen.insert(Json::array({uri, reference.at("range")}).dump()).second) continue;
        }
        result.push_back(reference);
    }
    return result;
}
Json lens(const Json& document, const Json& where, const Json& references, const string& provider, bool local) {
    const auto uri = uri_of(document);
    const auto unique = distinct_locations(references);
    return {{"range", where}, {"command", {
        {"title", std::to_string(unique.size()) + (local ? " local references" : " references")},
        {"command", "cxlsp.showReferences"}, {"arguments", Json::array({uri, where["start"], unique})}}},
        {"data", {{"provider", provider}, {"version", document["version"]}, {"kind", "references"}}}};
}
bool deferred(const Json& capabilities) {
    if (!capabilities.is_object() || !capabilities.contains("experimental")) return false;
    const auto& experimental = capabilities["experimental"];
    return experimental.is_object() && experimental.contains("cx") && experimental["cx"].is_object() &&
        experimental["cx"].contains("deferCodeLenses") && experimental["cx"]["deferCodeLenses"] == true;
}
Json eager_code_lenses(Session& session, const string& uri, const Json& document, std::size_t limit) {
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || facts->value("symbols", Json::array()).empty()) facts = editor_document(session.local_documents, uri);
    if (!facts) return Json::array();
    auto result = prepare_code_lenses_scoped(document, *facts, limit, &session);
    for (auto& item : result) {
        Json mapped = Json::array();
        for (const auto& location : item["command"]["arguments"][2])
            if (auto actual = cxlsp_location(session, location)) mapped.push_back(*actual);
        item["command"]["arguments"][2] = distinct_locations(mapped);
        item["command"]["title"] = std::to_string(item["command"]["arguments"][2].size()) +
            (item["data"]["provider"] == "cxlsp-source" ? " local references" : " references");
    }
    return result;
}
Json deferred_lens(const Json& item, const string& uri, const Session& session) {
    Json result = item;
    result.erase("command");
    result["data"]["uri"] = uri;
    result["data"]["snapshot"] = session.snapshot;
    result["data"]["range"] = item.at("range");
    return result;
}
Json prepare_code_lenses_scoped(const Json& document, const Json& facts,
                                std::size_t limit, const Session* session) {
    Json result = Json::array();
    if (!current(document, facts)) return result;
    const auto uri = uri_of(document);
    if (facts.contains("declarations") && facts["declarations"].is_array()) {
        const auto occurrences = facts.value("occurrences", Json::array());
        for (std::size_t index=0; index<facts["declarations"].size() && result.size()<limit; ++index) {
            const auto& declaration = facts["declarations"][index];
            const auto where = declaration.value("selectionRange", declaration.value("definition", Json::object()).value("range", declaration.value("range", Json{})));
            if (!offsets(document, where)) continue;
            Json references = Json::array();
            for (const auto& occurrence : occurrences)
                if (occurrence.is_object() && occurrence.value("symbol", std::size_t(-1)) == index &&
                    occurrence.contains("range") && occurrence["range"] != where) {
                    const auto bounds = offsets(document, occurrence.at("range"));
                    if (bounds && bounds->first < bounds->second)
                        references.push_back({{"uri", uri}, {"range", occurrence["range"]}});
                }
            result.push_back(lens(document, where, references, "cxlsp-source", true));
        }
    } else {
        const auto symbols = facts.value("symbols", Json::array());
        if (!symbols.is_array()) return result;
        std::vector<const Json*> pending;
        for (auto it = symbols.rbegin(); it != symbols.rend(); ++it) pending.push_back(&*it);
        while (!pending.empty() && result.size() < limit) {
            const auto& symbol = *pending.back();
            pending.pop_back();
            if (!current_symbol(symbol, document, uri)) continue;
            // Provider trees retain child declarations and their own references
            // even when the containing structural row has no identity.
            if (symbol.contains("children") && symbol.at("children").is_array()) {
                const auto& children = symbol.at("children");
                for (auto it = children.rbegin(); it != children.rend(); ++it) pending.push_back(&*it);
            }
            const auto where = symbol.value("selectionRange", symbol.value("range", Json{}));
            if (!offsets(document, where) || !symbol.contains("identity") || !symbol.at("identity").is_object()) continue;
            Json references = Json::array();
            for (const auto& reference : symbol.value("references", Json::array()))
                if (reference_binding(reference, document, uri, session)) references.push_back(reference);
            auto item = lens(document, where, references, symbol["identity"].value("provider", string{}), false);
            const auto& identity = symbol.at("identity");
            if (identity.contains("id") && identity.at("id").is_string() &&
                !identity.at("id").get_ref<const string&>().empty())
                item["data"]["identity"] = identity;
            result.push_back(std::move(item));
        }
    }
    return result;
}
}
Json prepare_code_lenses(const Json& document, const Json& facts, std::size_t limit) {
    return prepare_code_lenses_scoped(document, facts, limit, nullptr);
}
Json adapt_code_lenses(const Json& value, const Json&) { return value.is_array() ? value : Json::array(); }
Json code_lenses(Session& session, const Json& params, std::size_t limit) {
    string uri;
    auto document = current_editor_document(session, params, uri);
    document["uri"] = uri;
    auto result = eager_code_lenses(session, uri, document, limit);
    if (deferred(session.client_capabilities))
        for (auto& item : result) item = deferred_lens(item, uri, session);
    return result;
}
Json resolve_code_lens(Session& session, const Json& item) {
    if (!deferred(session.client_capabilities) || !item.is_object() || !item.contains("data") ||
        !item["data"].is_object() || !item["data"].contains("uri") || !item["data"]["uri"].is_string() ||
        !item["data"].contains("version") || !item["data"].contains("snapshot") ||
        !item["data"].contains("range") || !item.contains("range"))
        throw RpcFault(-32602, "Invalid code lens");
    const auto& data = item["data"];
    const auto uri = document_uri_key(data["uri"].get<string>());
    const auto* open = editor_document(session.documents, uri);
    if (!open) throw RpcFault(-32602, "The document is not open");
    if (data["version"] != open->at("version") || data["snapshot"] != session.snapshot)
        throw RpcFault(-32802, "The code lens is stale");
    auto document = *open;
    document["uri"] = uri;
    std::optional<Json> resolved;
    for (const auto& candidate : eager_code_lenses(session, uri, document, std::size_t(-1))) {
        if (deferred_lens(candidate, uri, session) != item) continue;
        if (resolved && *resolved != candidate)
            throw RpcFault(-32602, "Ambiguous code lens");
        resolved = candidate;
    }
    if (resolved) return *resolved;
    throw RpcFault(-32602, "Invalid code lens");
}
}
