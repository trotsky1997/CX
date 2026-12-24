// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <string_view>
#include <vector>

namespace cx::debug::linux_image {

struct Segment {
    std::uint64_t file_offset = 0;
    std::uint64_t virtual_address = 0;
    std::uint64_t file_size = 0;
    std::uint64_t memory_size = 0;
    bool executable = false;
};

struct Range {
    std::uint64_t begin = 0;
    std::uint64_t end = 0; // exclusive
};

struct Image {
    std::uint64_t bias = 0;
    std::vector<Range> executable_ranges;
};

enum class Error { none, invalid_input, missing_mapping, ambiguous_mapping, overflow };

struct Result {
    std::optional<Image> image;
    Error error = Error::none;
    explicit operator bool() const noexcept { return image.has_value(); }
};

namespace detail {
struct Mapping {
    std::uint64_t begin, end, offset;
    bool executable;
    std::string_view pathname;
};

inline bool number(std::string_view value, int base, std::uint64_t& out) {
    if (value.empty()) return false;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), out, base);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}

inline bool mapping(std::string_view line, Mapping& out) {
    std::string_view fields[5];
    std::size_t at = 0;
    for (auto& field : fields) {
        while (at < line.size() && line[at] == ' ') ++at;
        const auto end = line.find(' ', at);
        if (at == line.size() || end == std::string_view::npos) return false;
        field = line.substr(at, end - at);
        at = end + 1;
    }
    const auto dash = fields[0].find('-');
    if (dash == std::string_view::npos || fields[1].size() < 4) return false;
    Mapping parsed{};
    if (!number(fields[0].substr(0, dash), 16, parsed.begin) ||
        !number(fields[0].substr(dash + 1), 16, parsed.end) || parsed.begin >= parsed.end ||
        !number(fields[2], 16, parsed.offset)) return false;
    parsed.executable = fields[1][2] == 'x';
    while (at < line.size() && line[at] == ' ') ++at;
    parsed.pathname = line.substr(at);
    out = parsed;
    return true;
}

inline bool add(std::uint64_t a, std::uint64_t b, std::uint64_t& out) {
    if (b > std::numeric_limits<std::uint64_t>::max() - a) return false;
    out = a + b;
    return true;
}
} // namespace detail

// Parses caller-supplied Linux maps text. page_size must be the system page
// size. Pathname comparison is exact, including literal spaces.
inline Result resolve(std::string_view maps, std::string_view canonical_path,
                      const std::vector<Segment>& segments, std::uint64_t page_size) {
    if (canonical_path.empty() || page_size == 0 || (page_size & (page_size - 1)) != 0 || segments.empty())
        return {{}, Error::invalid_input};

    std::vector<detail::Mapping> rows;
    for (std::size_t begin = 0; begin < maps.size();) {
        const auto nl = maps.find('\n', begin);
        const auto line = maps.substr(begin, nl == std::string_view::npos ? maps.size() - begin : nl - begin);
        detail::Mapping row{};
        if (detail::mapping(line, row) && row.pathname == canonical_path) rows.push_back(row);
        if (nl == std::string_view::npos) break;
        begin = nl + 1;
    }
    if (rows.empty()) return {{}, Error::missing_mapping};

    std::optional<std::uint64_t> bias;
    for (const auto& row : rows) {
        if (!row.executable) continue;
        for (const auto& segment : segments) {
            if (!segment.executable || !segment.file_size) continue;
            const auto file_page = segment.file_offset & ~(page_size - 1);
            const auto virtual_page = segment.virtual_address & ~(page_size - 1);
            if (row.offset != file_page) continue;
            if (row.begin < virtual_page) return {{}, Error::invalid_input};
            const auto candidate = row.begin - virtual_page;
            if (bias && *bias != candidate) return {{}, Error::ambiguous_mapping};
            bias = candidate;
        }
    }
    if (!bias) return {{}, Error::missing_mapping};

    Image image; image.bias = *bias;
    for (const auto& segment : segments) {
        if (!segment.executable || segment.memory_size == 0) continue;
        std::uint64_t segment_end, begin, end;
        if (!detail::add(segment.virtual_address, segment.memory_size, segment_end) ||
            !detail::add(*bias, segment.virtual_address, begin) || !detail::add(*bias, segment_end, end))
            return {{}, Error::overflow};
        for (const auto& row : rows) {
            if (!row.executable) continue;
            const auto lo = std::max(begin, row.begin), hi = std::min(end, row.end);
            if (lo < hi) image.executable_ranges.push_back({lo, hi});
        }
    }
    if (image.executable_ranges.empty()) return {{}, Error::missing_mapping};
    std::sort(image.executable_ranges.begin(), image.executable_ranges.end(),
              [](const Range& a, const Range& b) { return a.begin < b.begin; });
    std::vector<Range> merged;
    for (const auto& range : image.executable_ranges) {
        if (!merged.empty() && range.begin <= merged.back().end) merged.back().end = std::max(merged.back().end, range.end);
        else merged.push_back(range);
    }
    image.executable_ranges = std::move(merged);
    return {std::move(image), Error::none};
}

} // namespace cx::debug::linux_image
