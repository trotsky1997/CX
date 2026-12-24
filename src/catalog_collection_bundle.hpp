// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::upstream_native {

// Collects an ordered array of ordinary collect_catalog_snapshot requests from
// their explicitly supplied local sources. A failing member is represented as
// an issue and does not discard successful members.
Json collect_catalog_snapshot_bundle(const Json& request);

} // namespace cx::upstream_native
