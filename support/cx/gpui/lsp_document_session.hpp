#pragma once

#include "lsp_document_diagnostics.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace cx::gpui {

enum class LspSessionError {
    document_not_open,
    already_open,
    duplicate_uri,
    invalid_uri,
    invalid_language,
    invalid_version,
    invalid_params,
    send_failed,
    busy,
    diagnostics_rejected
};

struct LspSessionFailure {
    LspSessionError error{};
    std::optional<LspDiagnosticsFailure> diagnostics;
};

// UI-thread-owned. The workspace must outlive the session. Send must consume or
// copy the notification before returning. False means it was not delivered.
// Call close before closing the corresponding workspace document.
class LspDocumentSession {
public:
    using Send = std::function<bool(const json::value&)>;

    LspDocumentSession(const DocumentWorkspace& workspace, Send send);
    LspDocumentSession(const LspDocumentSession&) = delete;
    LspDocumentSession& operator=(const LspDocumentSession&) = delete;
    LspDocumentSession(LspDocumentSession&&) = delete;
    LspDocumentSession& operator=(LspDocumentSession&&) = delete;

    [[nodiscard]] std::expected<void, LspSessionFailure>
    open(DocumentId document, std::string uri, std::string language_id);
    [[nodiscard]] std::expected<void, LspSessionFailure> change(DocumentId document);
    [[nodiscard]] std::expected<void, LspSessionFailure> close(DocumentId document);
    [[nodiscard]] std::expected<void, LspSessionFailure>
    publish(DocumentDiagnostics& panel, const json::value& params);

private:
    struct Entry {
        std::string uri;
        std::uint64_t workspace_version{};
        std::int64_t protocol_version{};
    };

    [[nodiscard]] bool send(const json::value& notification);

    const DocumentWorkspace& workspace_;
    Send send_;
    bool sending_{};
    std::map<DocumentId, Entry> documents_;
    // Retain the last sent version after close so late publications cannot
    // match a reopened URI in the same session.
    std::map<std::string, std::int64_t> last_versions_;
};

} // namespace cx::gpui
