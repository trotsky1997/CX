// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Queries one owning cxc.lowir-facts.v1 report. IDs are local to that report.
// Optional selectors are function, symbol, and temp. maxRecords bounds each
// returned collection and is capped by the caller-supplied record limit.
// pointerNullness projects only completed computed per-temporary states,
// separate from null branch edges; those rows imply no dereference safety.
nlohmann::json lowir_range_query(const nlohmann::json& report,
                                const nlohmann::json& request,
                                std::size_t record_limit = 16384);
}
