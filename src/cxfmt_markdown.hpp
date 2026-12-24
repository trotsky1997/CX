// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <string_view>

namespace cx::fmt {
// Formats supported fenced blocks, preserving all Markdown outside their bodies.
// Diagnostics from unsupported fenced languages are reported in document offsets.
Result format_markdown(std::string_view source, const Style& style = {});
} // namespace cx::fmt
