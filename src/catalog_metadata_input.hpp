// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"
#include <string>

namespace cx::upstream_native {

struct CatalogMetadataInput {
    // Owned bytes and the caller's logical name, with the gzip suffix removed.
    string logical_name;
    string bytes;
};

// Read an ordinary local file. For *.json.gz, decode gzip into owned bytes.
// max_shard_bytes bounds bytes read from disk. max_expanded_bytes bounds
// returned bytes, including for uncompressed files. Throws on failure.
// logical_name is supplied by the caller to preserve snapshot-relative paths.
CatalogMetadataInput read_catalog_metadata(const Path& file, string logical_name,
                                           const Bounds& bounds = {});

} // namespace cx::upstream_native
