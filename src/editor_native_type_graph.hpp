// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Read a report-local type graph from explicitly imported current CXC facts.
// Parameters contain typeId, optional compilerMaterial (an analyzer_materials
// index), optional explicit compileUnit within an aggregate compilerMaterial,
// and optional snapshot. The returned JSON owns its contents.
Json native_type_graph(const Session& session, const Json& params);
// Internal raw-report accessor for an already resolved graph selection.
// The returned reference is valid while the current session material lives.
const Json& native_type_graph_report(const Session& session, const Json& graph);

} // namespace cx::editor
