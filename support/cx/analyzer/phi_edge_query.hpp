// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Query phiEdgeRanges in one owning cxc.lowir-facts.v1 report.
// Selectors are function, symbol, phi, predecessor, destination and sourceTemp.
// sourceTemp accepts an explicit null (distinct from an absent field).
// maxRecords bounds the total returned rows and the number of functions.
nlohmann::json phi_edge_query(const nlohmann::json& report,
                              const nlohmann::json& request,
                              std::size_t record_limit = 16384);
}
