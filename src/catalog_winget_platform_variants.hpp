// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::upstream_native {

// Converts WinGet installer declarations into stable, normalized variants.
// Missing or malformed optional fields are represented by empty strings or
// empty arrays. Each result retains the source installer declaration.
Json normalize_winget_platform_variants(const Json& installers,
                                        const string& package_identifier,
                                        const string& package_version);

} // namespace cx::upstream_native
