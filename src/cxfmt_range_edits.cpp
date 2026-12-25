// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_range_edits.hpp"
#include "cxfmt_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace cx::fmt {
namespace {

struct Decoded {
    std::uint32_t value;
    std::size_t width;
};

Decoded decode(std::string_view s, std::size_t at) {
    const auto first = static_cast<unsigned char>(s[at]);
    if (first < 0x80) return {first, 1};
    if (first > 0xF4) return {0xFFFD, 1};
    std::size_t width = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC2 ? 2 : 1;
    if (width == 1 || at + width > s.size()) return {0xFFFD, 1};
    std::uint32_t value = first & (width == 2 ? 0x1F : width == 3 ? 0x0F : 0x07);
    for (std::size_t i = 1; i < width; ++i) {
        const auto byte = static_cast<unsigned char>(s[at + i]);
        if ((byte & 0xC0) != 0x80) return {0xFFFD, 1};
        value = (value << 6) | (byte & 0x3F);
    }
    if ((width == 2 && value < 0x80) || (width == 3 && value < 0x800) ||
        (width == 4 && value < 0x10000) || value > 0x10FFFF ||
        (value >= 0xD800 && value <= 0xDFFF)) return {0xFFFD, 1};
    return {value, width};
}

std::size_t line_start(std::string_view source, std::size_t line) {
    std::size_t at = 0;
    for (std::size_t current = 1; current < line && at < source.size(); ++current) {
        const auto nl = source.find_first_of("\r\n", at);
        if (nl == std::string_view::npos) return source.size();
        at = nl + 1;
        if (source[nl] == '\r' && at < source.size() && source[at] == '\n') ++at;
    }
    return at;
}

std::size_t content_end(std::string_view source, std::size_t start) {
    const auto nl = source.find_first_of("\r\n", start);
    return nl == std::string_view::npos ? source.size() : nl;
}

bool valid_edits(std::string_view source, const std::vector<Edit>& edits) {
    std::size_t previous_end = 0;
    bool first = true;
    for (const auto& edit : edits) {
        if (edit.range.begin > edit.range.end || edit.range.end > source.size()) return false;
        if (!first && edit.range.begin < previous_end) return false;
        previous_end = edit.range.end;
        first = false;
    }
    return true;
}

} // namespace

std::size_t utf16_offset(std::string_view source, Position position) {
    const std::size_t start = line_start(source, std::max<std::size_t>(position.line, 1));
    const std::size_t end = content_end(source, start);
    std::size_t at = start;
    std::size_t column = 1;
    const std::size_t requested = std::max<std::size_t>(position.column, 1);
    while (at < end && column < requested) {
        const Decoded cp = decode(source, at);
        const std::size_t units = cp.value > 0xFFFF ? 2 : 1;
        if (column + units > requested) break;
        at += cp.width;
        column += units;
    }
    return at;
}

Result format_range_edits(std::string_view source, Language language,
                          const Style& style, Utf16Range requested_range) {
    const std::size_t begin = utf16_offset(source, requested_range.start);
    const std::size_t end = utf16_offset(source, requested_range.end);
    const auto start = requested_range.start;
    const auto finish = requested_range.end;
    // Check the original positions before clamping: distinct positions
    // can map to the same byte at end-of-line or within a surrogate pair.
    const bool reversed = start.line > finish.line ||
        (start.line == finish.line && start.column > finish.column);
    if (reversed || begin > end) {
        Result result;
        result.ok = false;
        result.text.assign(source);
        result.diagnostics.push_back(detail::diagnostic(source, "range.invalid",
            "The requested range ends before it begins.", end, begin));
        return result;
    }

    // format has an optional ByteRange parameter. Wrap the range explicitly to
    // select that public API overload without relying on ambiguous conversion.
    Result result = format(source, language, style, std::optional<ByteRange>{ByteRange{begin, end}});
    if (!result.ok) return result;

    const auto bounds = result.effective_range.value_or(ByteRange{begin, end});
    std::stable_sort(result.edits.begin(), result.edits.end(),
        [](const Edit& a, const Edit& b) {
            if (a.range.begin != b.range.begin) return a.range.begin < b.range.begin;
            return a.range.end < b.range.end;
        });
    if (!valid_edits(source, result.edits) || std::any_of(result.edits.begin(), result.edits.end(), [&](const Edit& edit) {
            return edit.range.begin < bounds.begin || edit.range.end > bounds.end;
        })) {
        result.ok = false;
        result.edits.clear();
        result.text.assign(source);
        result.diagnostics.push_back(detail::diagnostic(source, "range.edits_overlap",
            "The formatter returned invalid or overlapping edits.", begin, end));
        return result;
    } else {
        result.text = apply_edits(source, result.edits);
    }
    return result;
}

} // namespace cx::fmt
