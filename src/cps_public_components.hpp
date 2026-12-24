// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

namespace cx::cps {

// Converts a normalized manifest and an explicit installation mapping into CPS.
// The mapping supplies cps_path or prefix, installedPath for binary products,
// includePaths for public include directories, and dependencyReferences for
// public dependencies. Paths in the mapping are relative to the installed root.
// Public references also establish package-level requires. Optional
// dependencyRequirements supplies version metadata by CPS package name;
// configuration is required when a reference explicitly uses @@.
// Optional moduleInterfaces maps declared public source paths to exported names
// and relative installedPath deliveries (source metadata, never portable BMIs).
// Optional moduleMetadata declares an installed path and complete explicit ABI
// identity for the existing cpp_module_metadata consumption boundary.
Result<Json> public_components(const Json& manifest, const Json& installation);

} // namespace cx::cps
