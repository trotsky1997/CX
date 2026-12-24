// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"
#include <string_view>

namespace cx::msvc {

// Scan C++20 module declarations using cx::lint's shared lexer. Returned source
// positions are byte offsets into source. Header imports are reported as
// requiring a caller supplied header-unit descriptor.
Json scan_manifest_module(std::string_view source);

} // namespace cx::msvc
