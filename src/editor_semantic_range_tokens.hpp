// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Return the LSP SemanticTokens data array for textDocument/semanticTokens/range.
// The current normalized facts must be present in Session::facts["documents"].
Json semantic_tokens_range(Session& session, const Json& params);

// Encode the current normalized semantic model over a complete document.
// Uses the same UTF-16 line and client overlap rules as range encoding.
Json semantic_tokens_document(const Session& session, const string& text, const Json& semantic);

} // namespace cx::editor
