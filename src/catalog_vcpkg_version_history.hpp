// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Imports only explicitly supplied local vcpkg version-history documents.
// Native paths are versions/<first-letter->/<port>.json plus
// versions/baseline.json, or those paths relative to a supplied versions root.
// Explicit legacy <prefix>/port.json observations remain supported.
// No registry lookup, alias merging, or remote access is performed.
//
// Caller integration: place the requested local documents in
// CollectionInput::documents using their logical checkout/versions-root paths,
// then pass the returned CollectionResult to existing catalog/history APIs.
CollectionResult collect_vcpkg_version_history(const CollectionInput& input,
                                               const Bounds& bounds = {});

} // namespace cx::upstream_native
