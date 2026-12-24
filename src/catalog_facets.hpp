// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"

namespace cx::upstream_native {

struct FacetBounds {
    std::size_t max_records = 500000;
    std::size_t max_input_bytes = 128u * 1024 * 1024;
    std::size_t max_report_bytes = 32u * 1024 * 1024;
};

// Offline report over supplied catalogs. Query filters retain query_catalog
// semantics. The limit applies to groups, after aggregation of all matches.
// Missing identity fields are represented explicitly in the report.
Json catalog_facets(const std::vector<Catalog>& catalogs, const Query& query,
                    const FacetBounds& bounds = {});

} // namespace cx::upstream_native
