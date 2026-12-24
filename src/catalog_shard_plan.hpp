#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"

#include <cstddef>
#include <map>
#include <string>

namespace cx::upstream_native {

// A value-owned export plan. Paths are logical, forward-slash-separated names
// relative to the future export directory; creating those files is the caller's
// responsibility.
struct ShardPlanOptions {
    std::size_t max_records_per_shard = 200000;
    std::size_t max_uncompressed_shard_bytes = 64u * 1024u * 1024u;
    bool index_record_ids = false;
    std::size_t max_indexed_record_ids = 4096;
    // Explicit metadata-only observations have their own readable manifest
    // format and never acquire the old native record/material contract.
    bool observation_records = false;
};

struct CatalogShardPlan {
    std::map<std::string, std::string> files;
};

// Plans a cx-upstream-catalog/1 export using the loader's JSONL shard format.
// Records are copied without normalization, and catalog metadata is retained in
// catalog.json. Throws std::invalid_argument for invalid options/input and
// std::length_error when a single record cannot fit within the byte bound.
CatalogShardPlan plan_catalog_shards(const Catalog& catalog,
                                     const ShardPlanOptions& options = {});

} // namespace cx::upstream_native
