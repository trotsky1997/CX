// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt_internal.hpp"

namespace cx::fmt::detail {
Layout layout_json(std::string_view source, const Style& style, std::string_view newline);
} // namespace cx::fmt::detail
