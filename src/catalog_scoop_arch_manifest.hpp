// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Reads only explicitly supplied Scoop manifest JSON documents. The caller
// should route Scoop collection requests to this adapter; it does not fetch
// buckets or execute install/update scripts.
CollectionResult collect_scoop_arch_manifest(const CollectionInput& input,
                                             const Bounds& bounds = {});

} // namespace cx::upstream_native
