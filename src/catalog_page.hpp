// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cx::upstream_native {

inline constexpr std::size_t catalog_page_max_limit = 1000;

// The indices distinguish records even when all native identity fields agree.
// All strings are owned by the cursor. The snapshot and query bindings are
// non-hashed serialized values and must be retained without modification.
struct CatalogPageCursor {
    std::string provider;
    std::string registry;
    std::string native_id;
    std::size_t catalog_index = 0;
    std::size_t record_index = 0;
    std::string snapshot_identity;
    std::string query_identity;
};

// Returns the same record projections as query_catalog. The limit is the
// maximum number of records on this page and must be in [1, max_limit].
// A null next cursor denotes the end of the supplied catalogs.
Json query_catalog_page(const std::vector<Catalog>& catalogs,
                        const Query& query,
                        const std::optional<CatalogPageCursor>& cursor = std::nullopt);

} // namespace cx::upstream_native
