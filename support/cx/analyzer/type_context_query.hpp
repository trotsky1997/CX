// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <nlohmann/json.hpp>
#include <cstddef>

namespace cx::analyzer {
// Query one compiler report. Selectors are optional and conjunctive.
// source + line + column selects a compiler point. source + beginByte +
// endByte selects an exact physical range. typeId selects a report-local ID.
// max_output bounds the total number of returned entries and graph nodes.
nlohmann::json type_context_query(const nlohmann::json& report,
                                  const nlohmann::json& request,
                                  std::size_t max_output = 4096);
}
