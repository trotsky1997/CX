// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::analyzer {

// IDs refer to the supplied Program's report. Null caller/callee filters select
// rows whose corresponding IDs are unknown. A reportId filter checks identity.
nlohmann::json call_effect_coverage_query(
    const nlohmann::json& report,
    const nlohmann::json& filters = nlohmann::json::object(),
    std::size_t limit = 4096);

} // namespace cx::analyzer
