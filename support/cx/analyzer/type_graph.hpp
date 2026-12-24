// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <cstddef>

namespace cx::analyzer {
// Builds an owning graph within one cxc.editor-facts.v1 report. Node identity
// is the numeric report type ID, scoped to the report's unit.
Json type_graph(const Json& report, const Json& root, std::size_t max_nodes);
}
