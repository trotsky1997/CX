// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_lint.hpp"
#include <span>

namespace cx::editor {

// Construct quick fixes for the supplied findings from the current document.
// document contains the current text and integer version. uri is its LSP URI.
// params is the textDocument/codeAction request, including range and context.
// Each action owns its versioned workspace edit. No edits are applied here.
Json editor_lint_fix_actions(const string& uri, const Json& document,
                             const Json& configuration,
                             std::span<const lint::Finding> findings,
                             const Json& params);

} // namespace cx::editor
