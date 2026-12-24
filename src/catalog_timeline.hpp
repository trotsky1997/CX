// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_history.hpp"
#include <cstddef>

namespace cx::upstream_native {

// Identity fields are exact, case-sensitive native catalog values.
struct CatalogTimelineQuery {
    string provider;
    string registry;
    string package;
    std::size_t limit = 100;
};

// Query an owning cx-catalog-history/1 document. Events follow observation
// indices, which define chronology even when timestamps are absent or equal.
// History stores the latest record for each id. Its version and revision are
// therefore record attributes, not independently captured event snapshots.
// Invalid documents or empty identity selectors raise std::invalid_argument.
Json catalog_timeline(const Json& history, const CatalogTimelineQuery& query);

// Convenience entry point for callers holding the original observations.
// Preserves per-observation record attributes when reporting events.
Json catalog_timeline(const std::vector<CatalogHistoryObservation>& observations,
                      const CatalogTimelineQuery& query);

} // namespace cx::upstream_native
