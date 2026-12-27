// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Query phiIncomingConstants in one cxc.lowir-facts.v1 Program.
// Selectors are materialId, function, symbol, predecessor, successor,
// destination and sourceTemp. A null sourceTemp selects reported nulls.
// maxRecords may further reduce limit. The limit also bounds function entries.
nlohmann::json phi_incoming_constants_query(const nlohmann::json& report,
    const nlohmann::json& filters = nlohmann::json::object(), std::size_t limit = 4096);
}
