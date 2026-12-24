// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_offline_query_plan.hpp"
#include "native_catalog.hpp"
namespace cx::upstream_native {
// Inventory only: preserves explicit root/snapshot identity and reads no shard.
OfflineCatalogIndex catalog_offline_index(const Path& root, const Json& manifest);
Json offline_catalog_query_plan(const Path&, const OfflineCatalogSelection& = {}, const Bounds& = {}, const string& snapshot = {});
Json offline_catalog_plan_json(const OfflineCatalogQueryPlan&);
}
