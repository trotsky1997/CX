// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt.hpp"

namespace cx::fmt {

// Plans whitespace edits in original UTF-8 byte coordinates. When range is
// supplied, an edit is emitted only if its entire whitespace range is inside it.
// The caller owns the source and applies the returned edits through the normal
// range pipeline. Unsupported directives and macro bodies are left intact.
std::vector<Edit> plan_preprocessor_layout(
    std::string_view source, Language language, const Style& style = {},
    std::optional<ByteRange> range = std::nullopt);

} // namespace cx::fmt
