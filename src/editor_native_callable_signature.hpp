// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {

// Resolve a callable type through explicit report-local wrapper relations.
// Parameters and material selection follow native_type_graph. The returned JSON
// owns its contents and describes type structure without asserting invocability.
Json native_callable_signature(const Session& session, const Json& params);

} // namespace cx::editor
