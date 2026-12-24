// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

struct BcrSourceVersions {
    // Each record contains name, version, native_id, revision, variant,
    // dependencies, metadata and source_path, ready for CollectionBuilder::add.
    Json records = Json::array();
    Json issues = Json::array();
};

// Parse one module from explicitly supplied BCR documents. Expected logical
// paths are modules/<name>/metadata.json and modules/<name>/<version>/source.json.
// No URLs are fetched and no recipes or module files are evaluated.
BcrSourceVersions parse_bcr_source_versions(const CollectionInput& input,
                                            const string& name);

// Caller integration: in collect_bcr, invoke this parser for each explicitly
// supplied module name. Append its issues to the collection diagnostics and
// pass each record's name, version, native_id, revision, variant, dependencies,
// metadata and source_path to CollectionBuilder::add in that order. Apply the
// collector's existing bounds and finish through CollectionBuilder::finish.
// This parser does not resolve dependencies or assert platform compatibility.

} // namespace cx::upstream_native
