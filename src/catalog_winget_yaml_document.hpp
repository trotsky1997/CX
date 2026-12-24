// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"
#include <string_view>

namespace cx::upstream_native {

// Read one local manifest. YAML scalars remain strings. JSON documents retain
// their native JSON types. Limits apply to the input and expanded node visits.
Json parse_winget_manifest_document(std::string_view bytes, const Bounds& bounds);

} // namespace cx::upstream_native
