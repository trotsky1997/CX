// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_rename.hpp"
namespace cx::editor {
struct HighlightOccurrence {
    SymbolOccurrence occurrence;
    int kind = 1;
};
std::vector<HighlightOccurrence> current_symbol_occurrences(Session& session);
Json document_highlights(const string& uri, const string& text, std::int64_t version,
                         const Json& position, const std::vector<HighlightOccurrence>& occurrences);
}
