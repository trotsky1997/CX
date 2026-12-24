// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxfmt.hpp"

namespace cx::fmt {

// A range expressed in LSP-style, one-based lines and UTF-16 code-unit columns.
struct Utf16Range {
    Position start;
    Position end;
};

// Converts a UTF-16 position to a UTF-8 byte offset. Lines and columns are
// one-based. Positions past the end of a line clamp to that line's content end.
std::size_t utf16_offset(std::string_view source, Position position);

// Formats the requested range and returns only safe, non-overlapping edits.
// The edit ranges are UTF-8 byte offsets into the original source, as in Edit.
Result format_range_edits(std::string_view source, Language language,
                          const Style& style, Utf16Range requested_range);

} // namespace cx::fmt
