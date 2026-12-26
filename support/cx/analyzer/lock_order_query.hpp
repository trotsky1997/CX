// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Find lock-order observations in one cxc.lowir-facts.v1 report. The query
// must provide report-local acquireSymbols and releaseSymbols arrays. Results
// are candidate orderings only; they do not establish concrete deadlocks.
nlohmann::json lock_order_query(const nlohmann::json& report,
                                const nlohmann::json& query);
}
