// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

// Adapter for a completed CPS resolution. `selected` uses the resolver's
// package/component/configuration records; package metadata is copied from
// the matching Package::raw and selected-component attributes.
Result<Json> material_record(const Resolution& resolution,
                             const std::vector<Package>& packages,
                             std::string_view backend);

} // namespace cx::cps
