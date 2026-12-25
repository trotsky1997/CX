// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Return an LSP Hover assembled from facts for the requested document position.
// Returns null when no native type or ownership fact is available there.
Json type_fact_hover(const Json& facts, const string& uri, const Json& position,
                     const Json& capabilities = Json::object());
} // namespace cx::editor
