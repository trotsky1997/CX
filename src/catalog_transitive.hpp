// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"

namespace cx::upstream_native {

struct TransitiveQuery {
    std::string direction = "dependencies"; // dependencies or dependents
    std::string id;
    std::string provider;
    std::string registry;
    std::size_t max_depth = 8;
    std::size_t max_nodes = 1000;
};

// Explores only records supplied in catalogs. Record identity is keyed by catalog
// index and native record ID; package names are used only to resolve declarations.
Json explore_catalog_transitive(const std::vector<Catalog> &catalogs,
                                const TransitiveQuery &query);

} // namespace cx::upstream_native
