// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"
#include "catalog_conan_revision_coordinates.hpp"

namespace cx::upstream_native {

// Import explicitly supplied JSON export pages. A page is either a recipe
// object or an object containing a `recipes` array of recipe objects.
// Each recipe has a `reference` (name/version[@user/channel]#rrev),
// optional `metadata` and `requires`, and an optional `packages` array.
// Packages contain `package_id`, `package_revision`, and optional
// `settings`, `options`, `requires` and `metadata` objects or arrays as
// appropriate. References and revision identifiers are treated as opaque
// coordinates after syntax parsing. No remote access or hash checks occur.
// Each distinct coordinate is emitted once. Its metadata retains every
// observation, including the logical source path and declared build data.
// Supplied pages do not establish complete revision history.
CollectionResult collect_conan_variant_coordinates(const CollectionInput&,
                                                    const Bounds& = {});

} // namespace cx::upstream_native
