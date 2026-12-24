// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
inline const Json* editor_document(const Json& documents, const string& uri) {
    if (!documents.is_object()) return nullptr;
    const auto key = document_uri_key(uri);
    for (auto it = documents.begin(); it != documents.end(); ++it)
        if (document_uri_key(it.key()) == key) return &it.value();
    return nullptr;
}
inline const Json& current_editor_document(const Session& session, const Json& params, string& uri) {
    if (!params.is_object() || !params.contains("textDocument") || !params["textDocument"].is_object() ||
        !params["textDocument"].contains("uri") || !params["textDocument"]["uri"].is_string())
        throw RpcFault(-32602, "A textDocument URI is required");
    uri = document_uri_key(params["textDocument"]["uri"].get<string>());
    const auto* document = editor_document(session.documents, uri);
    if (!document) throw RpcFault(-32602, "The document is not open");
    if (params["textDocument"].contains("version") && params["textDocument"]["version"] != document->at("version"))
        throw RpcFault(-32802, "The requested document version is stale");
    return *document;
}
inline const Json* current_editor_provider_document(const Session& session, const string& uri) {
    const auto* open = editor_document(session.documents, uri);
    if (!open || !session.provider_facts.is_object() || !session.provider_facts.contains("documents")) return nullptr;
    if (session.provider_facts.contains("snapshot") && session.provider_facts["snapshot"] != session.snapshot) return nullptr;
    const auto* facts = editor_document(session.provider_facts["documents"], uri);
    if (!facts || !facts->contains("version") || facts->at("version") != open->at("version")) return nullptr;
    if (facts->contains("sourceText") && facts->at("sourceText") != open->at("text")) return nullptr;
    return facts;
}
}

