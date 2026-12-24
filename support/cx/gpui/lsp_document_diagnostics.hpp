#pragma once

#include "document_diagnostics.hpp"
#include "cx/json.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace cx::gpui {

enum class LspDiagnosticsError {
    document_not_open,
    workspace_mismatch,
    uri_mismatch,
    workspace_version_mismatch,
    protocol_version_mismatch,
    invalid_params,
    invalid_diagnostic,
    invalid_range,
    invalid_text,
    capacity_exceeded,
    model_rejected
};

struct LspDiagnosticsFailure {
    LspDiagnosticsError error{};
    std::optional<std::size_t> row_index;
    std::optional<std::uint64_t> actual_workspace_version;
    std::optional<std::int64_t> actual_protocol_version;
    std::optional<DocumentDiagnosticsFailure> model_failure;
};

// The client owns the URI-to-document association and supplies the protocol
// version corresponding to expected_workspace_version. Publication versions
// must be present and integral. Positions use the LSP UTF-16 encoding.
// No model changes occur unless the complete publication is valid.
[[nodiscard]] std::expected<void, LspDiagnosticsFailure>
project_publish_diagnostics(const DocumentWorkspace& workspace,
                            DocumentDiagnostics& panel,
                            DocumentId document,
                            std::string_view client_uri,
                            std::uint64_t expected_workspace_version,
                            std::int64_t expected_protocol_version,
                            const json::value& params);

} // namespace cx::gpui
