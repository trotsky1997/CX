// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
#include <vector>

namespace cx::upstream_native {
// Query supported local catalog paths. catalog.json directories are visited
// shard by shard; manifest provider labels can exclude unrelated shards before
// opening them. Other input forms keep their established owning reader.
// Returned records own their data. A finite Query::limit bounds retained result
// candidates; an all-results query naturally owns all matching output records.
// Failed shards contribute no records and remain explicit in partial/errors.
Json query_catalog_paths(const std::vector<Path>&, const Query&, const Bounds& = {}, const string& snapshot = {});
}
