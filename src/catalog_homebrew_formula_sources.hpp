// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_collect.hpp"

namespace cx::upstream_native {

// Opt-in collection of static Formula/ Ruby source from supplied documents.
// This adapter does not evaluate Ruby or access external resources.
CollectionResult collect_homebrew_formula_sources(const CollectionInput&, const Bounds& = {});

} // namespace cx::upstream_native
