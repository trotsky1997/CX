// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {

// Adjust whitespace belonging to native C++ contract clauses in a layout.
// The source must be the source used to produce the layout's tokens.
void layout_cpp_contracts(Layout& layout, std::string_view source,
                          const Style& style, std::string_view newline);

} // namespace cx::fmt::detail
