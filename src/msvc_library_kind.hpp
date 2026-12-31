// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "document.hpp"
#include "filesystem.hpp"

#include <cstddef>
#include <vector>

namespace cx::msvc {

// Classify a local COFF archive. Results use libraryKind values import, static,
// mixed, or unknown. Unknown members and malformed archives are reported.
Json classify_library(const std::vector<unsigned char>& bytes);
Json classify_library_file(const Path& file);

} // namespace cx::msvc
