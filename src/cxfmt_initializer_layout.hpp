// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {
// Adjust initializer-list whitespace in an existing C++ layout. Token text and
// source ranges remain unchanged. Call after the ordinary C++ layout pass.
void layout_initializers(Layout& layout, std::string_view source,
                         const Style& style, std::string_view newline);
} // namespace cx::fmt::detail
