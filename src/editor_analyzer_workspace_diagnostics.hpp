// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Project a current Analyzer response into owning JSON values. Bindings are an
// array of objects containing uri, source, version and text. Source is the
// exact Analyzer source name. Locations require source, version and byte offset;
// an optional byte length defaults to zero.
Json project_analyzer_workspace_diagnostics(const Json& analysis, const Json& bindings);

// Read the Session's current Analyzer analysis and source bindings. This does
// not scan the workspace or launch a compiler.
Json analyzer_workspace_diagnostics(const Session& session);
} // namespace cx::editor
