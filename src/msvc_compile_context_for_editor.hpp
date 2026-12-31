// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"

namespace cx::msvc {

// Projects a normal plan and captured compiler inputs without running tools or
// reading files. Captures are keyed by the plan action's id. Each capture may
// contain argv (the complete, response-expanded compiler argument array) and
// sourceDependencies (the parsed MSVC /sourceDependencies JSON document).
// Missing captures and unresolved response files leave the context unavailable.
// The result contains editor contexts, materialRoles and per-action records.
Json compile_context_for_editor(const Json& plan, const Json& captures,
                                const Json& execution = Json::object());

} // namespace cx::msvc
