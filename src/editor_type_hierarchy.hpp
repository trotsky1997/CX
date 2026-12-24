// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Handles textDocument/prepareTypeHierarchy, typeHierarchy/supertypes, and
// typeHierarchy/subtypes. The caller connects these methods to normal LSP routing.
Json lsp_type_hierarchy(Session& session, const string& method, const Json& params);
} // namespace cx::editor
