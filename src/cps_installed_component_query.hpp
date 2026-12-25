// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

struct InstalledComponentQuery {
    string package;       // Empty selects the manifest's package.
    string configuration; // Empty selects all configurations.
    string component;     // Empty selects all components.
};

// Query an already parsed owning installation manifest. The result contains
// the matching owned files and borrowed runtime references separately.
// No artifact paths are opened, inspected or modified.
Result<Json> installed_component_query(const Json& manifest,
                                      const InstalledComponentQuery& = {});

// Read only the explicitly named owning manifest, relative to the prefix.
// The caller supplies its installed location. Require a portable relative
// file path and ordinary directories/file below the selected prefix.
// This preflight is not an atomic open or filesystem race guarantee.
// No directory discovery occurs.
Result<Json> installed_component_query(const Path& prefix, const Path& manifest_path,
                                      const InstalledComponentQuery& = {});

} // namespace cx::cps
