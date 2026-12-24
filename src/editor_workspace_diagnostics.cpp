// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_diagnostics.hpp"
#include "editor_current.hpp"
#include <map>

namespace cx::editor {
Json native_workspace_diagnostics(Session& session, const Json& params) {
    if (!params.is_object()) throw RpcFault(-32602, "Workspace diagnostics require object parameters");
    if (params.contains("identifier") && !params.at("identifier").is_null() && params.at("identifier") != "cxlsp")
        throw RpcFault(-32602, "Unknown diagnostic provider identifier");
    std::map<string, string> previous;
    if (params.contains("previousResultIds")) {
        const auto& ids = params.at("previousResultIds");
        if (!ids.is_array() || ids.size() > 4096) throw RpcFault(-32602, "previousResultIds must be an array of at most 4096 entries");
        for (const auto& entry : ids) {
            if (!entry.is_object() || !entry.contains("uri") || !entry.at("uri").is_string() || !entry.contains("value") || !entry.at("value").is_string() ||
                entry.at("uri").get_ref<const string&>().empty() || entry.at("uri").get_ref<const string&>().size() > 16384 || entry.at("value").get_ref<const string&>().size() > 256)
                throw RpcFault(-32602, "Each previous diagnostic result needs a bounded URI and result ID");
            const auto uri = document_uri_key(entry.at("uri").get<string>());
            const auto id = entry.at("value").get<string>();
            const auto [found, inserted] = previous.emplace(uri, id);
            if (!inserted && found->second != id) throw RpcFault(-32602, "Conflicting previous result IDs for the same document");
        }
    }
    Json result = Json::array(), next = Json::object();
    const auto& known = session.workspace_diagnostic_results;
    for (const auto& [name, document] : session.documents.items()) {
        const auto uri = document_uri_key(name);
        const auto id = "cxlsp:workspace-diagnostic:" + std::to_string(session.snapshot) + ":" + document.at("version").dump();
        const auto old = known.find(uri);
        const auto requested = previous.find(uri);
        const bool unchanged = old != known.end() && !old->value("closed", false) && requested != previous.end() &&
            old->value("resultId", string{}) == id && requested->second == id;
        Json row{{"uri", uri}, {"version", document.at("version")}, {"resultId", id}, {"kind", unchanged ? "unchanged" : "full"}};
        if (!unchanged) {
            Json diagnostics = Json::array();
            for (const auto& notification : diagnostic_notifications(session, uri)) {
                if (notification.value("method", string{}) != "textDocument/publishDiagnostics" || !notification.contains("params")) continue;
                const auto& data = notification.at("params");
                if (document_uri_key(data.value("uri", string{})) == uri && data.contains("diagnostics")) diagnostics = data.at("diagnostics");
            }
            row["items"] = std::move(diagnostics);
        }
        result.push_back(std::move(row));
        next[uri] = {{"resultId", id}, {"closed", false}};
    }
    // A previous report of a now-closed buffer is actively cleared once.
    // Retain its empty result only while the client still supplies that URI;
    // memory is bounded by current documents plus the finite previous-ID list.
    for (const auto& [uri, old] : known.items()) {
        if (next.contains(uri)) continue;
        const auto requested = previous.find(uri);
        const bool closed = old.value("closed", false);
        if (closed && requested == previous.end()) continue;
        const auto id = closed ? old.at("resultId").get<string>() : "cxlsp:workspace-diagnostic:closed:" + std::to_string(session.snapshot);
        const bool unchanged = closed && requested != previous.end() && requested->second == id;
        Json row{{"uri", uri}, {"version", nullptr}, {"resultId", id}, {"kind", unchanged ? "unchanged" : "full"}};
        if (!unchanged) row["items"] = Json::array();
        result.push_back(std::move(row));
        if (requested != previous.end()) next[uri] = {{"resultId", id}, {"closed", true}};
    }
    session.workspace_diagnostic_results = std::move(next);
    return {{"items", std::move(result)}};
}
}
