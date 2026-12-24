// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Read a report-local type graph from explicitly imported current CXC facts.
// Parameters contain typeId, optional compilerMaterial (an analyzer_materials
// index), and optional snapshot. The returned JSON owns its contents.
Json native_type_graph(const Session& session, const Json& params);

} // namespace cx::editor
