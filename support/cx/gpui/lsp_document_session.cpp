#include "lsp_document_session.hpp"

#include <limits>
#include <utility>

namespace cx::gpui {
namespace {

using Json = json::value;
using Object = json::object;
using Array = json::array;

std::unexpected<LspSessionFailure> fail(LspSessionError error) {
    return std::unexpected(LspSessionFailure{error, std::nullopt});
}

Json notification(const char* method, Json params) {
    return Object{{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}};
}

constexpr auto max_protocol_version = std::numeric_limits<std::int32_t>::max();

} // namespace

LspDocumentSession::LspDocumentSession(const DocumentWorkspace& workspace, Send send)
    : workspace_(workspace), send_(std::move(send)) {}

bool LspDocumentSession::send(const json::value& message) {
    if (!send_) return false;
    struct SendingGuard {
        bool& flag;
        explicit SendingGuard(bool& value) : flag(value) { flag = true; }
        ~SendingGuard() { flag = false; }
    } guard(sending_);
    return send_(message);
}

std::expected<void, LspSessionFailure>
LspDocumentSession::open(DocumentId document, std::string uri, std::string language_id) {
    if (sending_) return fail(LspSessionError::busy);
    if (!workspace_.is_open(document)) return fail(LspSessionError::document_not_open);
    const auto* doc = workspace_.document(document);
    if (!doc) return fail(LspSessionError::document_not_open);
    if (documents_.contains(document)) return fail(LspSessionError::already_open);
    if (uri.empty()) return fail(LspSessionError::invalid_uri);
    if (language_id.empty()) return fail(LspSessionError::invalid_language);
    for (const auto& [id, entry] : documents_) {
        if (entry.uri == uri) return fail(LspSessionError::duplicate_uri);
    }
    const auto previous = last_versions_.find(uri);
    const auto last = previous == last_versions_.end() ? 0 : previous->second;
    if (last >= max_protocol_version) return fail(LspSessionError::invalid_version);
    const std::int64_t version = last + 1;
    const auto workspace_version = doc->version();
    Json message = notification("textDocument/didOpen", Object{
        {"textDocument", Object{{"uri", uri}, {"languageId", std::move(language_id)},
                                {"version", version}, {"text", std::string(doc->text())}}}});
    if (!send(message)) return fail(LspSessionError::send_failed);
    last_versions_[uri] = version;
    documents_.emplace(document, Entry{std::move(uri), workspace_version, version});
    return {};
}

std::expected<void, LspSessionFailure> LspDocumentSession::change(DocumentId document) {
    if (sending_) return fail(LspSessionError::busy);
    const auto it = documents_.find(document);
    if (it == documents_.end() || !workspace_.is_open(document))
        return fail(LspSessionError::document_not_open);
    const auto* doc = workspace_.document(document);
    if (!doc) return fail(LspSessionError::document_not_open);
    auto& entry = it->second;
    const auto workspace_version = doc->version();
    if (workspace_version == entry.workspace_version) return {};
    if (workspace_version < entry.workspace_version || entry.protocol_version >= max_protocol_version)
        return fail(LspSessionError::invalid_version);
    const auto version = entry.protocol_version + 1;
    Json message = notification("textDocument/didChange", Object{
        {"textDocument", Object{{"uri", entry.uri}, {"version", version}}},
        {"contentChanges", Array{Object{{"text", std::string(doc->text())}}}}});
    if (!send(message)) return fail(LspSessionError::send_failed);
    entry.workspace_version = workspace_version;
    entry.protocol_version = version;
    last_versions_.at(entry.uri) = version;
    return {};
}

std::expected<void, LspSessionFailure> LspDocumentSession::close(DocumentId document) {
    if (sending_) return fail(LspSessionError::busy);
    const auto it = documents_.find(document);
    if (it == documents_.end() || !workspace_.is_open(document))
        return fail(LspSessionError::document_not_open);
    Json message = notification("textDocument/didClose", Object{
        {"textDocument", Object{{"uri", it->second.uri}}}});
    if (!send(message)) return fail(LspSessionError::send_failed);
    documents_.erase(it);
    return {};
}

std::expected<void, LspSessionFailure>
LspDocumentSession::publish(DocumentDiagnostics& panel, const json::value& params) {
    if (sending_) return fail(LspSessionError::busy);
    if (!params.is<Object>()) return fail(LspSessionError::invalid_params);
    const auto& object = params.as<Object>();
    const auto uri = object.find("uri");
    if (uri == object.end() || !uri->second.is<std::string>())
        return fail(LspSessionError::invalid_params);
    const auto& name = uri->second.as<std::string>();
    for (const auto& [document, entry] : documents_) {
        if (entry.uri != name) continue;
        auto result = project_publish_diagnostics(workspace_, panel, document, entry.uri,
                                                  entry.workspace_version, entry.protocol_version, params);
        if (!result)
            return std::unexpected(LspSessionFailure{LspSessionError::diagnostics_rejected, result.error()});
        return {};
    }
    return fail(LspSessionError::document_not_open);
}

} // namespace cx::gpui
