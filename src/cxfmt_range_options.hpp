// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "cxfmt.hpp"
#include <stdexcept>
#include <limits>

namespace cx {
inline void register_format_range_options(cli::Command& command, Options& options) {
    auto* start = command.option("--start-byte", options.format_start, "Start of UTF-8 byte range")->between(0, (std::numeric_limits<int>::max)());
    auto* end = command.option("--end-byte", options.format_end, "End of UTF-8 byte range")->between(0, (std::numeric_limits<int>::max)());
    start->needs(end);
    end->needs(start);
}

inline std::optional<fmt::ByteRange> project_format_range(const Options& options) {
    if (options.format_start == -1 && options.format_end == -1) return std::nullopt;
    if (options.format_start < 0 || options.format_end < options.format_start)
        throw std::invalid_argument("format byte range requires both ordered, nonnegative endpoints");
    return std::optional<fmt::ByteRange>(std::in_place,
        fmt::ByteRange{static_cast<std::size_t>(options.format_start), static_cast<std::size_t>(options.format_end)});
}
}
