// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {

// Formats top-level module and import declarations in a source-owned layout.
// Other tokens and whitespace are preserved.
void format_cpp2_import_gaps(Layout& layout, const Style& style,
                            std::string_view newline);

} // namespace cx::fmt::detail
