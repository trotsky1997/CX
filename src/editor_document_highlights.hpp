// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_rename.hpp"
namespace cx::editor {
struct HighlightOccurrence {
    SymbolOccurrence occurrence;
    int kind = 1;
};
// Highlights may show the valid subset. Rename must not silently produce
// a partial edit when an explicitly reported occurrence cannot be bound.
std::vector<HighlightOccurrence> current_symbol_occurrences(Session& session,
    std::vector<SymbolIdentity>* unavailable = nullptr);
// Read-only document-local display; these report-local observations must
// never be used as stable symbol occurrences or rename authorization.
Json native_report_document_highlights(const Session& session, const string& uri,
    const Json& position);
// nullopt means no current report-local selection; an engaged empty result
// means observed selection without an unambiguous explicit declaration.
std::optional<Json> native_report_document_declarations(const Session& session,
    const string& uri, const Json& position);
Json document_highlights(const string& uri, const string& text, std::int64_t version,
                         const Json& position, const std::vector<HighlightOccurrence>& occurrences);
}
