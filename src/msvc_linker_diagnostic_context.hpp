// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include "filesystem.hpp"

namespace cx::msvc {

// Parses linker diagnostics that identify a library or object on the line,
// including LNK unresolved-symbol diagnostics. The original message is kept
// verbatim; a path is included only when the input names an object file.
Json linker_diagnostic_context(const string& text, const Path& directory);

} // namespace cx::msvc
