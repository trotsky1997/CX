// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"

namespace cx::fmt::detail {
// Only static-lifetime LF/CRLF literals are returned. The borrowed source
// is read synchronously to select a literal; no view of its storage escapes.
inline std::string_view selected_newline(std::string_view source, const Style& style) {
    if (style.newline == Newline::lf) return "\n";
    if (style.newline == Newline::crlf) return "\r\n";
    const auto at = source.find('\n');
    return at != std::string_view::npos && at && source[at-1] == '\r' ? "\r\n" : "\n";
}
} // namespace cx::fmt::detail
