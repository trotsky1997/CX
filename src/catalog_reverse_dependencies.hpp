// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::upstream_native {

// Queries a local normalized catalog document with top-level `records` and
// `edges` arrays. Each record has `id` and `identity` fields; each edge has
// `from` and `to` record IDs. `upstream` identifies the record whose
// dependents are requested. Optional package selectors are matched against
// the dependent record identity. Pagination is bounded to 1000 results.
struct ReverseDependencyQuery {
    string upstream;
    string package;
    string provider;
    string registry;
    string version;
    bool transitive = false;
    size_t offset = 0;
    size_t limit = 100;
};

Json query_catalog_reverse_dependencies(const Json &catalog,
                                        const ReverseDependencyQuery &query);

} // namespace cx::upstream_native
