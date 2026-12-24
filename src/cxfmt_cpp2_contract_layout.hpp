// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {

// Adjust only contract-owned gaps in an existing Cpp2 layout. Token spelling,
// parameter formatting and indentation remain owned by the caller.
void layout_cpp2_contracts(Layout& layout, const Style& style);

} // namespace cx::fmt::detail
