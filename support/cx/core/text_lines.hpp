#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

enum class TextLineErrorCode : std::uint8_t {
    line_out_of_range,
    offset_out_of_range,
    column_out_of_range,
    invalid_utf8_boundary,
    inside_crlf,
    inside_surrogate_pair,
};

enum class TextLineCoordinate : std::uint8_t {
    line,
    byte_offset,
    byte_column,
    utf16_column,
};

// value is the supplied coordinate, including when it is out of range.
// line identifies the requested line for column errors.
struct TextLineError {
    TextLineErrorCode kind;
    TextLineCoordinate coordinate;
    std::size_t value;
    std::size_t line;

    constexpr bool operator==(const TextLineError &) const noexcept = default;
};

// All coordinates are zero-based. Columns exclude line terminators.
struct TextLinePosition {
    std::size_t line;
    std::size_t byte_column;
    std::size_t utf16_column;

    constexpr bool operator==(const TextLinePosition &) const noexcept = default;
};

// [start, end) contains line content. [end, next_start) contains its
// terminator, if any. For the final line, end == next_start == byte_size().
struct TextLineRange {
    std::size_t start;
    std::size_t end;
    std::size_t next_start;

    constexpr bool operator==(const TextLineRange &) const noexcept = default;
};

// Owns an immutable copy of validated UTF-8 bytes and their line ranges.
// LF and CRLF terminate lines. A bare CR is ordinary content. Every input
// has at least one line, and a terminal LF or CRLF creates a final empty line.
// No normalization is performed. The supplied TextView must remain valid and
// unmodified during construction only. Copies share immutable storage.
// Views returned by utf8() and line_text() remain valid while an index owning
// that storage exists. Allocation failures propagate to the caller.
class TextLineIndex {
    struct Storage {
        std::string bytes;
        std::vector<TextLineRange> lines;

        explicit Storage(TextView text) : bytes(text.utf8()) {
            std::size_t start = 0;
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                if (bytes[i] != '\n')
                    continue;
                const std::size_t end = i > start && bytes[i - 1] == '\r' ? i - 1 : i;
                lines.push_back({start, end, i + 1});
                start = i + 1;
            }
            lines.push_back({start, bytes.size(), bytes.size()});
        }
    };

    std::shared_ptr<const Storage> storage_;

    // The input is validated UTF-8 and at points to a scalar's first byte.
    [[nodiscard]] std::size_t scalar_bytes(std::size_t at) const noexcept {
        const auto lead = static_cast<unsigned char>(storage_->bytes[at]);
        if (lead < 0x80u) return 1;
        if (lead < 0xE0u) return 2;
        if (lead < 0xF0u) return 3;
        return 4;
    }

    [[nodiscard]] std::size_t utf16_width(std::size_t at) const noexcept {
        return scalar_bytes(at) == 4 ? 2 : 1;
    }

    [[nodiscard]] static TextLineError line_error(std::size_t line) noexcept {
        return {TextLineErrorCode::line_out_of_range, TextLineCoordinate::line, line, line};
    }

  public:
    explicit TextLineIndex(TextView text) : storage_(std::make_shared<Storage>(text)) {}

    // Copying also handles rvalues, leaving both objects usable.
    TextLineIndex(const TextLineIndex &) noexcept = default;
    TextLineIndex &operator=(const TextLineIndex &) noexcept = default;

    [[nodiscard]] std::size_t byte_size() const noexcept { return storage_->bytes.size(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return storage_->lines.size(); }

    [[nodiscard]] std::string_view utf8() const & noexcept { return storage_->bytes; }
    void utf8() && = delete;
    void utf8() const && = delete;

    [[nodiscard]] Result<TextLineRange, TextLineError> line_range(std::size_t line) const {
        if (line >= line_count())
            return std::unexpected(line_error(line));
        return storage_->lines[line];
    }

    [[nodiscard]] Result<std::string_view, TextLineError> line_text(std::size_t line) const & {
        if (line >= line_count())
            return std::unexpected(line_error(line));
        const auto range = storage_->lines[line];
        return std::string_view(storage_->bytes).substr(range.start, range.end - range.start);
    }
    void line_text(std::size_t) && = delete;
    void line_text(std::size_t) const && = delete;

    // Offset may equal byte_size(). A terminator's first byte maps to the
    // preceding line's end. The LF inside CRLF has no position and is rejected.
    // UTF-8 continuation bytes are rejected rather than rounded.
    [[nodiscard]] Result<TextLinePosition, TextLineError>
    position_at(std::size_t offset) const {
        constexpr auto coord = TextLineCoordinate::byte_offset;
        if (offset > byte_size())
            return std::unexpected(TextLineError{TextLineErrorCode::offset_out_of_range,
                                                  coord, offset, 0});
        const auto &lines = storage_->lines;
        const auto it = std::upper_bound(lines.begin(), lines.end(), offset,
            [](std::size_t value, const TextLineRange &range) { return value < range.start; });
        const auto line = static_cast<std::size_t>(it - lines.begin() - 1);
        const auto range = lines[line];
        if (offset > range.end)
            return std::unexpected(TextLineError{TextLineErrorCode::inside_crlf, coord, offset, line});
        if (offset < byte_size() &&
            detail::is_utf8_continuation_char(storage_->bytes[offset]))
            return std::unexpected(TextLineError{TextLineErrorCode::invalid_utf8_boundary,
                                                  coord, offset, line});
        std::size_t units = 0;
        for (std::size_t i = range.start; i < offset; i += scalar_bytes(i))
            units += utf16_width(i);
        return TextLinePosition{line, offset - range.start, units};
    }

    // Byte columns may point at the content end, but never into a terminator
    // or into a UTF-8 scalar. Returned offsets are absolute byte offsets.
    [[nodiscard]] Result<std::size_t, TextLineError>
    offset_at_byte(std::size_t line, std::size_t column) const {
        constexpr auto coord = TextLineCoordinate::byte_column;
        if (line >= line_count())
            return std::unexpected(line_error(line));
        const auto range = storage_->lines[line];
        if (column > range.end - range.start)
            return std::unexpected(TextLineError{TextLineErrorCode::column_out_of_range,
                                                  coord, column, line});
        const std::size_t offset = range.start + column;
        if (offset < range.end && detail::is_utf8_continuation_char(storage_->bytes[offset]))
            return std::unexpected(TextLineError{TextLineErrorCode::invalid_utf8_boundary,
                                                  coord, column, line});
        return offset;
    }

    // UTF-16 columns count code units, with supplementary scalars taking two.
    // A column between the two units of a surrogate pair is invalid.
    [[nodiscard]] Result<std::size_t, TextLineError>
    offset_at_utf16(std::size_t line, std::size_t column) const {
        constexpr auto coord = TextLineCoordinate::utf16_column;
        if (line >= line_count())
            return std::unexpected(line_error(line));
        const auto range = storage_->lines[line];
        std::size_t units = 0;
        for (std::size_t i = range.start; i < range.end; i += scalar_bytes(i)) {
            if (units == column)
                return i;
            const std::size_t width = utf16_width(i);
            if (column > units && column - units < width)
                return std::unexpected(TextLineError{TextLineErrorCode::inside_surrogate_pair,
                                                      coord, column, line});
            units += width;
        }
        if (units == column)
            return range.end;
        return std::unexpected(TextLineError{TextLineErrorCode::column_out_of_range,
                                              coord, column, line});
    }
};

} // namespace cx
