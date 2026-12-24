// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_backend.hpp"

namespace cx::msvc {

// Plan explicitly declared MSVC header-unit compilations in dependency order.
// Each unit has name, kind (quote or angle), header, and optional imports
// containing logical unit names.
Json header_unit_actions(const Json& units, const Path& output_directory);

// Executable compiler actions for explicit logical spellings and physical
// header paths. The request carries directory/outputDirectory, units, the
// selected runtime/configuration/standard and optional common unitTemplate.
Json header_unit_plan(const Json& toolchain, const Json& request);

} // namespace cx::msvc
