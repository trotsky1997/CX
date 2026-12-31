// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Queries one report's report-local LowIR symbol identities. Optional filters
// are function (name), symbol, materialId, instruction, opcode and order.
// The returned JSON retains compiler records and their coverage separately.
nlohmann::json atomic_observations(const nlohmann::json& report,
                                   const nlohmann::json& query);
}
