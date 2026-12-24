// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_backend.hpp"

namespace cx::msvc {

// Parse a loaded MSVC /sourceDependencies document without opening files.
// Paths are resolved against directory and lexically normalized.
// The result contains version, records, modules and headerUnits. Each record
// contains source, provides, modules and headerUnits. provides is a logical
// module name or null. Module rows contain name and bmi. Header-unit rows
// contain name and bmi, with name holding the producer's header spelling.
Json parse_module_dependency_scan(const Json& document, const Path& directory);

} // namespace cx::msvc
