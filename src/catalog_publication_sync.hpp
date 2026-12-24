// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_local_publication.hpp"

namespace cx::upstream_native {
// Install one observation snapshot into a local publication. An empty snapshot
// selects the source's active snapshot. Published IDs are immutable.
// A completed destination snapshot with the same ID can be resumed and activated.
// Throws the catalog reader's errors or filesystem errors on failure.
Json sync_catalog_publication(const Path& source, const Path& destination,
                              const string& snapshot = {}, const Bounds& bounds = {});
}
