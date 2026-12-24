// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"
#include <vector>

namespace cx::upstream_native {

// An explicitly supplied historical manifest and its version-database entry.
// The entry identifies the snapshot even when the manifest uses a different
// representation for its version. Both version identities must agree.
struct VcpkgFeatureSnapshot {
    Json version;
    Json manifest;
};

// Normalize a port manifest. Missing collections remain null, while explicitly
// empty collections remain empty. Invalid field types throw invalid_argument.
// The returned source field retains all original manifest fields.
Json normalize_vcpkg_feature_manifest(const Json& manifest);

// Normalize a versions/<letter>-/<port>.json document using only explicitly
// supplied snapshots. No manifest is inferred from a different version, scheme,
// port revision, or git-tree. Entries without matching snapshots have null
// featureMetadata. The result preserves database order and native version fields.
// Conflicting snapshots and malformed entries throw invalid_argument.
Json normalize_vcpkg_feature_versions(
    const string& port, const Json& database,
    const std::vector<VcpkgFeatureSnapshot>& snapshots = {});

} // namespace cx::upstream_native
