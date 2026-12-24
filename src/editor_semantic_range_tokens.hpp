// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Return the LSP SemanticTokens data array for textDocument/semanticTokens/range.
// The current normalized facts must be present in Session::facts["documents"].
Json semantic_tokens_range(Session& session, const Json& params);

} // namespace cx::editor
