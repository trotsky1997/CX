// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"
#include "editor_project_context_selection.hpp"

namespace cx::editor {

// Return owning dependency facts for the explicitly selected project context.
// The request identifies the open source document and may carry its version,
// snapshot, and material selector. No filesystem or remote discovery is used.
Json editor_module_dependency_context(Session& session, const Json& params);

} // namespace cx::editor
