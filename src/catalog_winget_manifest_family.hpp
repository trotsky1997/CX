// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::upstream_native {

// Normalizes an already-parsed WinGet multi-manifest family. The input is an
// object with optional `version`, `defaultLocale`, `installers`, and `locales`
// members. This function performs no I/O and does not resolve any references.
//
// Caller integration: pass the parsed documents belonging to one local
// PackageIdentifier-Version family as `family`. Keep the returned object as
// provider metadata or map its `variants` entries into catalog records; each
// variant includes the complete installer declaration and its dependencies.
// Missing family material is reported in `missing` rather than inferred.
Json normalize_winget_manifest_family(const Json& family);

} // namespace cx::upstream_native
