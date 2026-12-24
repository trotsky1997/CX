// SPDX-License-Identifier: Apache-2.0
#include "catalog_offline_query_plan.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::upstream_native {

bool operator==(const OfflineCatalogScope& a, const OfflineCatalogScope& b) {
    return a.catalog_identity == b.catalog_identity &&
           a.selection.provider == b.selection.provider &&
           a.selection.coordinate == b.selection.coordinate;
}

bool operator!=(const OfflineCatalogScope& a, const OfflineCatalogScope& b) {
    return !(a == b);
}

OfflineCatalogQueryPlan plan_offline_catalog_query(
    const OfflineCatalogIndex& index, const OfflineCatalogSelection& selection) {
    if (index.catalog_identity.empty())
        throw std::invalid_argument("empty catalog identity");
    if ((selection.provider && selection.provider->empty()) ||
        (selection.coordinate && selection.coordinate->empty()))
        throw std::invalid_argument("empty selection key");

    OfflineCatalogQueryPlan plan;
    plan.scope = {index.catalog_identity, selection};
    std::set<std::string> paths;
    for (const auto& shard : index.shards) {
        if (shard.path.empty() || !paths.insert(shard.path).second)
            throw std::invalid_argument("empty or duplicate shard path");
        if (shard.provider && shard.provider->empty())
            throw std::invalid_argument("empty shard provider");
        if (std::any_of(shard.coordinates.begin(), shard.coordinates.end(),
                        [](const std::string& key) { return key.empty(); }))
            throw std::invalid_argument("empty shard coordinate");

        if (selection.provider && shard.provider &&
            *selection.provider != *shard.provider)
            continue;
        if (selection.coordinate && shard.coordinates_complete &&
            std::find(shard.coordinates.begin(), shard.coordinates.end(),
                      *selection.coordinate) == shard.coordinates.end())
            continue;

        auto& destination = shard.available ? plan.readable_shards : plan.missing_shards;
        destination.push_back(shard.path);
    }
    std::sort(plan.readable_shards.begin(), plan.readable_shards.end());
    std::sort(plan.missing_shards.begin(), plan.missing_shards.end());
    return plan;
}

} // namespace cx::upstream_native
