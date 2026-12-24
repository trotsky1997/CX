// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {
// Call after layout_cpp's ordinary whitespace passes and before rendering gaps.
// Applies to native C++ requires expressions and declaration constraints.
void layout_cpp29_requires_groups(Layout& layout, std::string_view source,
                                  const Style& style, std::string_view newline);
} // namespace cx::fmt::detail
