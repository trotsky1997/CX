// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

namespace cx::upstream_native {

// A normalized vcpkg version field. `scheme` preserves the vcpkg field name,
// `value` is its string value, and `port_version` is the independent integer
// port revision used by vcpkg.
struct VcpkgVersion {
    string scheme;
    string value;
    int port_version = 0;
};

// Reads one of vcpkg's supported version fields in the established priority
// order, followed by the optional port-version field. Returns false for an
// absent/empty version, a non-integer port-version, or a negative revision.
bool normalize_vcpkg_version(const Json& record, VcpkgVersion& output);

// Returns the record's native version scheme key, or an empty string when no
// supported non-empty string version is present.
string vcpkg_version_scheme(const Json& record);

// Builds provenance for a catalog revision, retaining vcpkg's git-tree and
// port-version fields in the same shape used by collect_vcpkg.
Json vcpkg_revision(const Json& record);

} // namespace cx::upstream_native
