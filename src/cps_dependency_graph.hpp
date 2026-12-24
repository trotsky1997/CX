// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

// Builds a deterministic graph from the same package inputs and roots passed to
// resolve(). A failed resolution is returned unchanged; no partial graph is made.
Result<Json> dependency_graph(const std::vector<Package>& packages,
                              const Strings& requested_components,
                              const ResolveOptions& options = {});

} // namespace cx::cps
