// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx::msvc {

// Plan the optional MSVC std and std.compat module builds from explicitly
// declared local paths. Optional availableFiles is a caller-supplied inventory;
// no discovery or execution is performed. units exposes the same declarations
// for the native module graph, with matching language/CRT/configuration identity.
Json std_module_plan(const Json& toolchain, const Json& request);

} // namespace cx::msvc
