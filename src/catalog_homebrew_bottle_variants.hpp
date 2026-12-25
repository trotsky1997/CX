// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"
#include <vector>

namespace cx::upstream_native {

struct HomebrewBottleVariant {
    string name;
    string version;
    string platform;
    Json revision = 0;
    Json rebuild = 0;
    Json dependencies = Json::array();
};

// Describe dependency roles and native requirements without evaluating formulas.
Json homebrew_formula_dependencies(const Json& formula);

// Extract current-snapshot formula variants from a supplied Homebrew JSON object.
// Platform is the native bottle tag. An empty tag denotes a formula without
// bottles or platform variations. No bottle URLs or checksums are extracted.
std::vector<HomebrewBottleVariant> homebrew_bottle_variants(const Json& formula);

} // namespace cx::upstream_native
