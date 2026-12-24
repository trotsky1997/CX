// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_backend.hpp"

namespace cx::msvc {

// Extracts file dependencies from an .rc file without invoking a resource compiler.
// search_directories is an ordered JSON array of explicit directory paths. Relative
// directories are resolved against the source file's parent directory.
//
// Result format: cx-msvc-resource-dependencies/1. Paths are normalized absolute
// paths. Every diagnostic includes a one-based source line and column.
Json resource_dependencies(const Path& source, const Json& search_directories);
// Follow only explicit quoted includes. Unresolved/macro/preprocessor-dependent
// material stays in diagnostics; this is a literal dependency graph, not rc.exe.
Json resource_dependency_closure(const Path& source, const Json& search_directories);

} // namespace cx::msvc
