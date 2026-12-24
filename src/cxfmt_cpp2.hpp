// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {

// Formats the supported subset of Cpp2 declarations and block delimiters.
Layout layout_cpp2(std::string_view source, const Style& style,
                   std::string_view newline);

} // namespace cx::fmt::detail
