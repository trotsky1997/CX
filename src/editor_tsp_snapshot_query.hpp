// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Query the current session's editor facts. The returned JSON owns all values.
// Parameters contain textDocument.uri, range, and an optional snapshot.
// Results contain snapshot, status, declaredType, computedType, expectedType,
// and declarations. Missing type facts are represented by null.
Json native_snapshot_query(const Session& session, const Json& params);

} // namespace cx::editor
