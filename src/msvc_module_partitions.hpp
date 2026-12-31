// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"

namespace cx::msvc {

// Build a deterministic MSVC module/partition dependency plan from normalized
// module declarations. `modules` is an array of objects with:
//   source: source path or stable source identifier (string)
//   module: primary module name (string)
//   partition: partition name (string or null; omitted means primary module)
//   interface: whether the declaration is exported (boolean)
//   imports: optional array of {"resolved": logical module name} objects
//   headerImports: optional array; header units are not resolved by this planner
// `configuration` is the normalized build configuration identity. Each config
// gets its own IFC directory. The returned `units` are in dependency order and
// include requiredIfc paths for named imports. Diagnostics are returned for
// missing/duplicate providers and unsupported declarations. No files are read
// or written and no compiler is invoked.
//
// Caller integration: in msvc_modules, pass the normalized module declaration
// array and configuration identity to this function; use each returned unit's
// `ifc` as the /ifcOutput path, and its `requiredIfc` entries as /reference
// arguments. Treat `diagnostics` entries with severity "error" as plan errors.
Json module_partition_plan(const Json& modules, const string& configuration);

} // namespace cx::msvc
