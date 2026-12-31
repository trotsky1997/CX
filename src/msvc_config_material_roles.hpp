// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"

namespace cx::msvc {
// Owning IDE/dependency view of one real MSVC plan. Roles come from structured
// declarations and producer edges; no path suffixes or file observations are
// used. Execution states require the matching normal build/check action row
// and its producedOutputs/reusedOutputs declaration.
Json config_material_roles(const Json& plan, const Json& execution = Json::object());
} // namespace cx::msvc
