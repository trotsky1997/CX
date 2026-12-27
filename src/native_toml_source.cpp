// SPDX-License-Identifier: Apache-2.0
#include "native_toml_source.hpp"

namespace cx::toml_native {
unsigned char SourceCursor::byte_at(std::size_t i) const noexcept {
    return static_cast<unsigned char>(source_[i]);
}

SourceCursor::SourceCursor(std::string_view source) noexcept : source_(source) {
    if (source_.size() >= 3 && byte_at(0) == 0xef &&
        byte_at(1) == 0xbb && byte_at(2) == 0xbf) {
        point_.byte = 3;
        bom_bytes_ = 3;
    }
}

SourceUnit SourceCursor::peek() const noexcept {
    const auto at = point_;
    const SourceSpan empty{at, at};
    if (at.byte == source_.size()) return {SourceStatus::end, empty, 0};
    const auto remaining = source_.size() - at.byte;
    const auto first = byte_at(at.byte);
    std::size_t width = 1;
    std::uint32_t scalar = first;
    bool newline = false;
    if (first == '\r') {
        if (remaining < 2 || byte_at(at.byte + 1) != '\n')
            return {SourceStatus::lone_cr, empty, 0};
        width = 2;
        scalar = '\n';
        newline = true;
    } else if (first == '\n') {
        newline = true;
    } else if (first >= 0x80) {
        std::uint32_t minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            width = 2; scalar = first & 0x1f; minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            width = 3; scalar = first & 0x0f; minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            width = 4; scalar = first & 0x07; minimum = 0x10000;
        } else return {SourceStatus::invalid_utf8, empty, 0};
        if (width > remaining) return {SourceStatus::invalid_utf8, empty, 0};
        for (std::size_t i = 1; i < width; ++i) {
            const auto byte = byte_at(at.byte + i);
            if ((byte & 0xc0) != 0x80) return {SourceStatus::invalid_utf8, empty, 0};
            scalar = (scalar << 6) | (byte & 0x3f);
        }
        if (scalar < minimum || scalar > 0x10ffff ||
            (scalar >= 0xd800 && scalar <= 0xdfff))
            return {SourceStatus::invalid_utf8, empty, 0};
    }
    SourcePoint next = at;
    next.byte += width; // width is checked against remaining bytes above.
    if (newline) {
        if (at.line == static_cast<std::size_t>(-1))
            return {SourceStatus::coordinate_overflow, empty, 0};
        ++next.line;
        next.column = 1;
    } else {
        if (at.column == static_cast<std::size_t>(-1))
            return {SourceStatus::coordinate_overflow, empty, 0};
        ++next.column;
    }
    return {newline ? SourceStatus::newline : SourceStatus::scalar, {at, next}, scalar};
}

SourceUnit SourceCursor::consume() noexcept {
    const auto unit = peek();
    if (unit.status == SourceStatus::scalar || unit.status == SourceStatus::newline)
        point_ = unit.span.end;
    return unit;
}
} // namespace cx::toml_native
