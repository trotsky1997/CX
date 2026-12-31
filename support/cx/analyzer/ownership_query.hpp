// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>

namespace cx::analyzer {
using Json = nlohmann::json;

// Queries ownership and lifetime evidence from an existing analyzer report.
// This function does not infer ownership from type or source spelling.
Json ownership_query(const Json& analysis, const Json& query);
} // namespace cx::analyzer
