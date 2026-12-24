// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_rename.hpp"

namespace cx::editor {

// Occurrences must be compiler-confirmed and mapped to editable source.
// Only occurrences in this document snapshot participate in selection.
Json prepare_rename_at(const string& uri, const string& text,
                       std::int64_t version, const Json& position,
                       const std::vector<SymbolOccurrence>& occurrences);

// LSP prepareRename handler. Returns null when no safe selection exists.
Json typed_prepare_rename(Session& session, const Json& params);

} // namespace cx::editor
