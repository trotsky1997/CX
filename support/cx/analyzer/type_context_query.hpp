// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::analyzer {
// Query one compiler report. Selectors are optional and conjunctive.
// source + line + column selects a one-based compiler byte point. source + beginByte +
// endByte selects an exact physical range; source + byteOffset selects a raw
// zero-based position inside a complete physical half-open byte extent, never
// a presumed point or UTF-16 position. typeId selects a report-local ID.
// max_output bounds the total number of returned entries and graph nodes.
nlohmann::json type_context_query(const nlohmann::json& report,
                                  const nlohmann::json& request,
                                  std::size_t max_output = 4096);
}
