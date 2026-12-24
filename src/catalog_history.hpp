// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"
#include <vector>

namespace cx::upstream_native {

// Each entry is one caller-ordered observation. scope is the logical comparison
// boundary; complete is trusted caller-supplied evidence for that boundary.
struct CatalogHistoryObservation {
    CollectionResult result;
    string scope;
    string observed_at;
    bool complete = false;
};

// Produces deterministic cx-catalog-history/1 JSON from local collection
// results only. No source discovery, hashing, or remote access is performed.
Json catalog_history(const std::vector<CatalogHistoryObservation>& observations);

} // namespace cx::upstream_native
