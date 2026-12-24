// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {

// These requests use the current open document, including unsaved changes.
// An optional textDocument.version must match the open document version.
Json structural_folding_ranges(Session&, const Json& params);
Json structural_selection_ranges(Session&, const Json& params);

} // namespace cx::editor
