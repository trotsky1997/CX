// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Provider contract: the current provider document contains a `symbols` array.
// Each entry has a string `id`, optional string/null `parentId`, `name`, numeric
// LSP `kind`, `range` and `selectionRange`. Positions use UTF-16 code units.
// Entries belong to the containing document. Optional `uri` and `version`
// fields must match that document. Optional `detail` and `deprecated` are
// copied to DocumentSymbol results. IDs are opaque and scoped to the document.
//
// Handles the params of textDocument/documentSymbol. Returns DocumentSymbol[]
// when the client advertises hierarchicalDocumentSymbolSupport, otherwise
// SymbolInformation[]. Missing or stale provider facts yield an empty array.
// Malformed entries and invalid parent chains are omitted.
Json native_document_symbols(Session&, const Json& params);
} // namespace cx::editor
