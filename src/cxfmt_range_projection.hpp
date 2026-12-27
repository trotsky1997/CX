// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt.hpp"
#include <stdexcept>

namespace cx::detail {
inline std::optional<fmt::ByteRange> project_format_range_values(int start, int end) {
    if (start == -1 && end == -1) return std::nullopt;
    if (start < 0 || end < start)
        throw std::invalid_argument("format byte range requires both ordered, nonnegative endpoints");
    return std::optional<fmt::ByteRange>(
        fmt::ByteRange{static_cast<std::size_t>(start), static_cast<std::size_t>(end)});
}
} // namespace cx::detail
