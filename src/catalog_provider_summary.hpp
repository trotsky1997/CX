// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

#include <cstddef>
#include <vector>

namespace cx::upstream_native {

struct CatalogProviderSummaryBounds {
    std::size_t max_records = 500000;
};

// Summarizes normalized records already held in the supplied local catalogs.
// Records are grouped by their provider and registry identity. Missing identity
// fields remain explicit null values in the output. Material availability is
// reported as available, unavailable, or unknown; absence of a declaration is
// unknown and is not treated as unavailable.
Json catalog_provider_summary(
    const std::vector<Catalog>& catalogs,
    const CatalogProviderSummaryBounds& bounds = {});

} // namespace cx::upstream_native
