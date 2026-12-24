// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

struct InstalledResourceQuery {
    string package;       // Empty selects the manifest's package.
    string component;     // Empty selects all owners.
    string target;        // Empty selects all targets.
    string configuration; // Empty selects all configurations.
    string kind;          // Empty selects all resource kinds.
};

// Query explicit owned files in a parsed owning installation manifest.
// Paths are prefix-relative. Runtime references are not owned files.
// The result contains package, status (found or missing), and files.
// No filesystem operations are performed.
Result<Json> installed_resource_query(const Json& manifest,
                                      const InstalledResourceQuery& = {});

} // namespace cx::cps
