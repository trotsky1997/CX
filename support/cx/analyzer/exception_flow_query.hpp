// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <cstddef>

namespace cx::analyzer {
// Query one cxc.lowir-facts.v1 report. Function names and symbols are
// report-local. At least one selector is required. The caller attaches
// material identity and snapshot when dispatching the query.
Json exception_flow_query(const Json& report, const Json& query,
                          std::size_t max_records = 256);
}
