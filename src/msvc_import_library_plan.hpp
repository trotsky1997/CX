// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include "filesystem.hpp"

namespace cx::msvc {

// Build a deterministic, filesystem-only plan from an MSVC project description.
// The input uses the project's existing configuration and target JSON model:
// configurations is an array of {name, targets}, and each target may provide
// output, importLibrary, definitionFile, pdb, and runtimeDllConsumers.
// importLibrary is deliberately opt-in; it is never inferred from output.
Json import_library_plan(const Json& project, const Path& project_directory);

} // namespace cx::msvc
