// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {

// Extract folding ranges from the current open document, including unsaved changes.
// An optional textDocument.version must match the open document version.
Json folding_ranges(Session&, const Json& params);

} // namespace cx::editor
