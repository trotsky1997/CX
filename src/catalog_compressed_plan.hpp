#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "catalog_shard_plan.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace cx::upstream_native {

// Callback returning an RFC 1952 gzip payload for the supplied uncompressed
// shard bytes. Returning an empty string for non-empty input signals that
// compression could not be performed (triggering uncompressed fallback when
// enabled).
using GzipCompressor = std::function<std::string(std::string_view)>;

struct CompressedShardPlanOptions {
    // Version label embedded in compressed shard filenames (e.g. "v1").
    std::string shard_version = "v1";
    // Retained as an explicit unsupported legacy request. Normal publication
    // uses the caller's immutable snapshot and this explicit version token.
    bool include_content_hash = false;
    // Keeps a shard uncompressed ("compression": "none") when compression is
    // disabled, the compressor returns empty output for non-empty bytes, or
    // require_smaller_output is true and compressed bytes do not shrink.
    bool fallback_to_uncompressed = true;
    // Only emits a gzip shard when compressed.size() < uncompressed.size().
    bool require_smaller_output = true;
    // Set false to bypass compression while still updating manifest size fields
    // and retaining observation metadata/scope (requires fallback_to_uncompressed).
    bool compress = true;
    // Optional compressor override; defaults to encode_catalog_gzip.
    GzipCompressor compressor;
};

// Uses the bounded existing gzip writer with the default catalog byte limits.
std::string encode_catalog_gzip(std::string_view uncompressed);

// Transforms an actual cx-catalog-observation-shards/1 CatalogShardPlan into
// versioned gzip shard paths with updated manifest sizes/encoding, retaining
// all observation metadata, coverage, sharding, and scope. Rejects protected
// cx-upstream-catalog/1 plans and non-metadata-only manifests.
CatalogShardPlan compress_catalog_shard_plan(
    const CatalogShardPlan& plan,
    const CompressedShardPlanOptions& options = {});

// Convenience overload that plans observation shards from a Catalog and
// transforms the resulting cx-catalog-observation-shards/1 plan. Requires
// shard_options.observation_records == true.
CatalogShardPlan compress_catalog_shard_plan(
    const Catalog& catalog,
    const ShardPlanOptions& shard_options,
    const CompressedShardPlanOptions& compress_options = {});

} // namespace cx::upstream_native
