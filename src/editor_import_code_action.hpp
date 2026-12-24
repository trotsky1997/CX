// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Produce quick fixes from current provider unresolvedSymbols observations.
// Each observation contains an LSP range and a planner-compatible origin.
Json editor_import_code_actions(const Session& session, const Json& params);

} // namespace cx::editor
