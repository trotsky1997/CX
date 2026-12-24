// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Interprets explicit function/wrapper type records from a validated report graph.
Json callable_signature(const Json& root, const Json& records, bool graph_truncated);
}
