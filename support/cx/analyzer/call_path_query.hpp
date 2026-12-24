// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Search one cxc.lowir-facts.v1 Program using compiler-owned symbol IDs.
// Required request fields are fromSymbol and toSymbol. Optional bounds are
// maxDepth (0..64, default 8) and maxNodes (1..4096, default 4096).
// A self path has zero edges. Edge records are returned without rewriting
// their source or instruction identities. No external resolution is performed.
Json call_path_query(const Json& report, const Json& request);
}
