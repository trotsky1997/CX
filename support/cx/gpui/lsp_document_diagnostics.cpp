#include "lsp_document_diagnostics.hpp"

#include "cx/core/text_line_map.hpp"

#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui {
namespace {

using Json = json::value;
using Object = json::object;
using Array = json::array;

const Json* field(const Json& value, std::string_view key) {
    if (!value.is<Object>()) return nullptr;
    const auto& object = value.as<Object>();
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

std::optional<std::int64_t> signed_integer(const Json& value) {
    if (value.is<std::int64_t>()) return value.as<std::int64_t>();
    if (value.is<std::uint64_t>()) {
        const auto n = value.as<std::uint64_t>();
        if (n <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return static_cast<std::int64_t>(n);
    }
    return std::nullopt;
}

std::optional<std::size_t> position_integer(const Json& value) {
    std::uint64_t n{};
    if (value.is<std::uint64_t>()) n = value.as<std::uint64_t>();
    else if (value.is<std::int64_t>() && value.as<std::int64_t>() >= 0)
        n = static_cast<std::uint64_t>(value.as<std::int64_t>());
    else return std::nullopt;
    // LSP uinteger is limited to 2^31 - 1.
    if (n > 0x7fffffffULL || n > std::numeric_limits<std::size_t>::max())
        return std::nullopt;
    return static_cast<std::size_t>(n);
}

std::optional<SourcePosition> position(const Json& value) {
    const auto* line = field(value, "line");
    const auto* character = field(value, "character");
    if (!line || !character) return std::nullopt;
    const auto l = position_integer(*line);
    const auto c = position_integer(*character);
    if (!l || !c) return std::nullopt;
    return SourcePosition{*l, *c};
}

LspDiagnosticsFailure failure(LspDiagnosticsError error,
                              std::optional<std::size_t> row = std::nullopt) {
    return {error, row, std::nullopt, std::nullopt, std::nullopt};
}

std::expected<DocumentDiagnosticRecord, LspDiagnosticsFailure>
project_row(const Json& row, std::size_t index, const TextLineMap& lines) {
    const auto* message = field(row, "message");
    const auto* range = field(row, "range");
    if (!message || !message->is<std::string>() || !range)
        return std::unexpected(failure(LspDiagnosticsError::invalid_diagnostic, index));
    const auto* start = field(*range, "start");
    const auto* end = field(*range, "end");
    if (!start || !end)
        return std::unexpected(failure(LspDiagnosticsError::invalid_range, index));
    const auto first = position(*start);
    const auto last = position(*end);
    if (!first || !last)
        return std::unexpected(failure(LspDiagnosticsError::invalid_range, index));
    const auto begin_byte = lines.byte_at(*first);
    const auto end_byte = lines.byte_at(*last);
    if (!begin_byte || !end_byte || *begin_byte > *end_byte)
        return std::unexpected(failure(LspDiagnosticsError::invalid_range, index));

    DocumentDiagnosticRecord record;
    record.id = static_cast<DiagnosticId>(index) + 1;
    record.begin = *begin_byte;
    record.end = *end_byte;
    record.message = message->as<std::string>();
    record.severity = DiagnosticSeverity::info;
    if (const auto* severity = field(row, "severity")) {
        const auto n = signed_integer(*severity);
        if (!n || *n < 1 || *n > 4)
            return std::unexpected(failure(LspDiagnosticsError::invalid_diagnostic, index));
        if (*n == 1) record.severity = DiagnosticSeverity::error;
        else if (*n == 2) record.severity = DiagnosticSeverity::warning;
    }
    if (const auto* code = field(row, "code")) {
        if (code->is<std::string>()) record.code = code->as<std::string>();
        else if (code->is<std::int64_t>()) record.code = std::to_string(code->as<std::int64_t>());
        else if (code->is<std::uint64_t>()) record.code = std::to_string(code->as<std::uint64_t>());
        else return std::unexpected(failure(LspDiagnosticsError::invalid_diagnostic, index));
    }
    return record;
}

} // namespace

std::expected<void, LspDiagnosticsFailure>
project_publish_diagnostics(const DocumentWorkspace& workspace,
                            DocumentDiagnostics& panel,
                            DocumentId document,
                            std::string_view client_uri,
                            std::uint64_t expected_workspace_version,
                            std::int64_t expected_protocol_version,
                            const json::value& params) {
    if (&panel.workspace() != &workspace)
        return std::unexpected(failure(LspDiagnosticsError::workspace_mismatch));
    if (!workspace.is_open(document))
        return std::unexpected(failure(LspDiagnosticsError::document_not_open));
    const auto* doc = workspace.document(document);
    if (!doc) return std::unexpected(failure(LspDiagnosticsError::document_not_open));
    const auto* uri = field(params, "uri");
    const auto* version = field(params, "version");
    const auto* diagnostics = field(params, "diagnostics");
    if (!uri || !uri->is<std::string>() || !diagnostics || !diagnostics->is<Array>())
        return std::unexpected(failure(LspDiagnosticsError::invalid_params));
    if (uri->as<std::string>() != client_uri)
        return std::unexpected(failure(LspDiagnosticsError::uri_mismatch));
    if (doc->version() != expected_workspace_version) {
        auto error = failure(LspDiagnosticsError::workspace_version_mismatch);
        error.actual_workspace_version = doc->version();
        return std::unexpected(error);
    }
    if (!version) return std::unexpected(failure(LspDiagnosticsError::invalid_params));
    const auto protocol_version = signed_integer(*version);
    if (!protocol_version)
        return std::unexpected(failure(LspDiagnosticsError::invalid_params));
    if (*protocol_version != expected_protocol_version) {
        auto error = failure(LspDiagnosticsError::protocol_version_mismatch);
        error.actual_protocol_version = *protocol_version;
        return std::unexpected(error);
    }
    const auto& rows = diagnostics->as<Array>();
    if (rows.size() > panel.maximum_count() ||
        rows.size() >= std::numeric_limits<DiagnosticId>::max())
        return std::unexpected(failure(LspDiagnosticsError::capacity_exceeded));

    const auto text = TextView::check(doc->text());
    if (!text) return std::unexpected(failure(LspDiagnosticsError::invalid_text));
    const auto lines = TextLineMap::create(*text);
    if (!lines) return std::unexpected(failure(LspDiagnosticsError::invalid_text));

    std::vector<DocumentDiagnosticRecord> records;
    records.reserve(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        auto record = project_row(rows[i], i, *lines);
        if (!record) return std::unexpected(record.error());
        records.push_back(std::move(*record));
    }
    auto replaced = panel.replace(document, expected_workspace_version, records);
    if (!replaced) {
        auto error = failure(LspDiagnosticsError::model_rejected, replaced.error().record_index);
        error.model_failure = replaced.error();
        return std::unexpected(error);
    }
    return {};
}

} // namespace cx::gpui
