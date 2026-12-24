// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Returns an owning, report-local graph for typeId. compilerMaterial selects
// an analyzer_materials index when more than one current CXC report exists.
Json native_type_alias_chain(const Session& session, const Json& params);
} // namespace cx::editor
