// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Builds the update_catalog delta contract: added, changed, removed, withdrawn,
// sources, and coverage. A missing id becomes withdrawn only when both results
// declare the same non-empty scope and both declare complete=true.
Json collection_delta(const CollectionResult& previous, const CollectionResult& current);

} // namespace cx::upstream_native
