// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Query one cxc.lowir-facts.v1 Program. Select with symbol or exact function
// name. Optional maxDepth bounds traversal in both directions (default 8).
// The result owns all copied facts and never resolves symbols outside report.
Json call_graph_query(const Json& report, const Json& request);
}
