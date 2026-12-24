// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

#include <vector>

namespace cx::cps {

// Converts already-loaded CPS descriptors into the local catalog record shape.
// This operation is in-memory only; the parent owns catalog insertion.
Result<Json> collect_catalog(const std::vector<Package>& packages,
                             const string& registry,
                             const string& snapshot);

} // namespace cx::cps
