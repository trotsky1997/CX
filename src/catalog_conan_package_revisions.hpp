// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Import explicitly supplied Conan revision documents from CollectionInput.
// Each document is a JSON object with a recipe reference and its binaries:
// {
//   "reference": "lib/1.0@user/channel#recipe_revision",
//   "metadata": {"license": "MIT"},
//   "requires": ["other/2.0"],
//   "packages": [{
//     "package_id": "opaque-id", "package_revision": "opaque-revision",
//     "settings": {"os": "Linux", "compiler.libcxx": "libstdc++11"},
//     "options": {"shared": false}, "requires": ["other/2.0#r:id#p"],
//     "metadata": {}
//   }]
// }
// The @user/channel suffix is optional. Recipe and package revisions must be
// explicit. Metadata and requires are optional at either level. Package IDs
// and revisions are opaque strings. Documents may contain multiple binaries.
//
// Caller integration: include this header, compile the matching .cpp, populate
// CollectionInput::documents with logical paths and JSON text, then call
// collect_conan_package_revisions(input, bounds). Consume records, coverage and
// issues through the existing CollectionResult pipeline. No filesystem access,
// network requests, recipe execution or Conan installation is required.
CollectionResult collect_conan_package_revisions(const CollectionInput&, const Bounds& = {});

} // namespace cx::upstream_native
