// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
namespace cx::upstream_native {
struct CatalogCompletionBounds { std::size_t max_records = 500000, max_items = 4096; };
// Prefix completion retains each observed native identity/version/variant;
// ordering is display ordering and never selects an alternative package.
Json complete_catalog_packages(const std::vector<Catalog>&, const Query&, const CatalogCompletionBounds& = {});
}
