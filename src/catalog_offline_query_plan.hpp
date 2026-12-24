// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace cx::upstream_native {

// Coordinates are supplied by the local catalog index. Their spelling is
// preserved exactly, including case and any version information.
struct OfflineCatalogShard {
    std::string path;
    std::optional<std::string> provider;
    std::vector<std::string> coordinates;
    bool coordinates_complete = false;
    bool available = false;
};

struct OfflineCatalogIndex {
    // Stable identity of the indexed catalog snapshot, supplied by its reader.
    std::string catalog_identity;
    std::vector<OfflineCatalogShard> shards;
};

struct OfflineCatalogSelection {
    std::optional<std::string> provider;
    std::optional<std::string> coordinate;
};

// Identifies the logical scope of a query result, including its snapshot.
struct OfflineCatalogScope {
    std::string catalog_identity;
    OfflineCatalogSelection selection;
};

bool operator==(const OfflineCatalogScope&, const OfflineCatalogScope&);
bool operator!=(const OfflineCatalogScope&, const OfflineCatalogScope&);

struct OfflineCatalogQueryPlan {
    OfflineCatalogScope scope;
    std::vector<std::string> readable_shards;
    std::vector<std::string> missing_shards;

    bool complete() const noexcept { return missing_shards.empty(); }
};

// Selects local shards using index metadata only. Unknown provider labels and
// incomplete coordinate lists cannot exclude a shard. Paths are returned in
// lexical order. Availability is supplied by the local reader's inventory.
// Throws std::invalid_argument for an empty catalog identity or shard path,
// duplicate paths, or empty supplied selection/index keys.
OfflineCatalogQueryPlan plan_offline_catalog_query(
    const OfflineCatalogIndex&, const OfflineCatalogSelection& = {});

} // namespace cx::upstream_native
