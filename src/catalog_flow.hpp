#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"
#include <functional>

namespace cx::upstream_native {
struct SyncOptions { Bounds bounds; bool replace=false; bool offline=false; };
Json sync_catalog(const string& source,const Path& store,const SyncOptions& = {});
Json index_catalog(const Catalog&,const Path& database);
Json index_catalog_incremental(const Catalog&,const Path& database);
Json query_catalog_index(const Path& database,const Query&);
Json publish_catalog(const Catalog&,const Path& destination,const StoreOptions& = {});
Catalog update_catalog(const Catalog&,const Json& delta,const string& snapshot_id,const Bounds& = {});
using PipelineAction = std::function<Json(const Json&)>;
Json catalog_pipeline(const Path& state_file,const Json& steps,const PipelineAction&);
Json catalog_candidates(const std::vector<Catalog>&,const Json& request);
Catalog native_index_catalog(const Path&,const Bounds& = {});
} // namespace cx::upstream_native
