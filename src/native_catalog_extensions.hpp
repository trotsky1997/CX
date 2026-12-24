#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"
#include <string_view>
namespace cx::upstream_native {
std::string decode_catalog_gzip(std::string_view, std::size_t max_expanded);
Catalog load_ingest_catalog(const Path &, const Bounds & = {});
Json diff_catalogs(const Catalog &, const Catalog &, std::size_t limit = 25);
Json catalog_dependents(const std::vector<Catalog> &, const Query &);
Json catalog_exports(const std::vector<Catalog> &, const Query &);
}
