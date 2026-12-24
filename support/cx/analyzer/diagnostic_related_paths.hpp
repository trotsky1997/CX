// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer {
// Bounds apply independently to each diagnostic. The root is at depth zero.
struct RelatedPathLimits {
    std::size_t events = 4096;
    std::size_t depth = 64;
};

// Projects an owning cx-analyzer-report/1 into related source and reason events.
// Locations are copied verbatim. No filesystem access or source edits occur.
// The returned JSON owns all diagnostics, reasons and positions it contains.
Json project_related_paths(const Json& report, RelatedPathLimits limits = {});
}
