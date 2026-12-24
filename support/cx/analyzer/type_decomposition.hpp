// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Decomposes explicit type relations within a single report-local graph.
Json type_decomposition(Json root, Json records, bool graph_truncated);
}
