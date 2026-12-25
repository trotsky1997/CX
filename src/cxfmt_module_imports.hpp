// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {
// Applies C++ module/import declaration spacing to an existing C++ layout.
// Declaration order and token spelling remain source-owned.
void format_module_import_gaps(Layout& layout, std::string_view source, const Style& style, std::string_view newline);
} // namespace cx::fmt::detail
