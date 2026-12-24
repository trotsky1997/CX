// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {

// Compute LSP SelectionRange[] from the supplied UTF-8 source and UTF-16 positions.
Json selection_ranges(const string& source, const Json& positions);

// Resolve the current open document, including unsaved changes.
Json selection_range_request(Session&, const Json& params);

} // namespace cx::editor
