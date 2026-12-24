// SPDX-License-Identifier: Apache-2.0
#include "editor_code_lens.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <set>

namespace cx::editor {
namespace {
bool current(const Json& document, const Json& facts) {
    return document.is_object() && facts.is_object() && document.contains("version") &&
        facts.contains("version") && document["version"] == facts["version"];
}
string uri_of(const Json& document) { return document.value("uri", string{}); }
std::optional<std::pair<std::size_t,std::size_t>> offsets(const Json& document, const Json& range) {
    try {
        const auto& text = document.at("text").get_ref<const string&>();
        const auto first = position_offset(text, range.at("start")), last = position_offset(text, range.at("end"));
        if (first <= last) return std::pair{first,last};
    } catch (const std::exception&) {}
    return std::nullopt;
}
Json lens(const Json& document, const Json& where, const Json& references, const string& provider, bool local) {
    const auto uri = uri_of(document);
    return {{"range", where}, {"command", {
        {"title", std::to_string(references.size()) + (local ? " local references" : " references")},
        {"command", "cxlsp.showReferences"}, {"arguments", Json::array({uri, where["start"], references})}}},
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
    auto result = prepare_code_lenses(document, *facts, limit);
    for (auto& item : result) {
        Json mapped = Json::array();
        for (const auto& location : item["command"]["arguments"][2])
            if (auto actual = cxlsp_location(session, location)) mapped.push_back(*actual);
        item["command"]["arguments"][2] = std::move(mapped);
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
}
Json prepare_code_lenses(const Json& document, const Json& facts, std::size_t limit) {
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
                    occurrence.contains("range") && occurrence["range"] != where)
                    references.push_back({{"uri", uri}, {"range", occurrence["range"]}});
            result.push_back(lens(document, where, references, "cxlsp-source", true));
        }
    } else for (const auto& symbol : facts.value("symbols", Json::array())) {
        if (result.size() >= limit) break;
        const auto where = symbol.value("selectionRange", symbol.value("range", Json{}));
        if (!offsets(document, where) || !symbol.contains("identity")) continue;
        Json references = Json::array();
        for (const auto& reference : symbol.value("references", Json::array()))
            if (reference.is_object() && reference.contains("uri") && reference.contains("range")) references.push_back(reference);
        result.push_back(lens(document, where, references, symbol["identity"].value("provider", string{}), false));
    }
    return result;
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
    for (const auto& candidate : eager_code_lenses(session, uri, document, std::size_t(-1)))
        if (deferred_lens(candidate, uri, session) == item) return candidate;
    throw RpcFault(-32602, "Invalid code lens");
}
}
