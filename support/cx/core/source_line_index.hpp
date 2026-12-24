#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "unicode.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

struct SourcePosition {
    std::size_t line{};
    std::size_t character{}; // Zero-based UTF-16 code units.
    constexpr bool operator==(const SourcePosition &) const noexcept = default;
};

enum class SourceLineErrorCode : std::uint8_t {
    out_of_range,
    invalid_boundary,
    invalid_utf8,
    size_overflow,
};

enum class SourceLineOperation : std::uint8_t {
    byte_to_position,
    position_to_byte,
    line_text,
    update,
    create,
};

class SourceLineError {
    SourceLineErrorCode kind_;
    SourceLineOperation operation_;
    std::size_t offset_;

  public:
    constexpr SourceLineError(SourceLineErrorCode kind, SourceLineOperation operation,
                              std::size_t offset) noexcept
        : kind_(kind), operation_(operation), offset_(offset) {}
    [[nodiscard]] constexpr SourceLineErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr SourceLineOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::size_t offset() const noexcept { return offset_; }
    constexpr bool operator==(const SourceLineError &) const noexcept = default;
};

// Byte offsets may designate EOF. LF and CRLF terminate lines; a lone CR is
// content. The start of a terminator maps to the preceding line's end.
// The byte between CR and LF and the middle of a UTF-8 scalar are invalid.
// A UTF-16 position inside a surrogate pair is invalid. Columns beyond the
// content of a line are rejected. Empty input has one empty line, and a final
// terminator creates a final empty line.
namespace source_line_detail {

struct Line {
    std::size_t begin;
    std::size_t end;
};

[[nodiscard]] inline std::vector<Line> make_lines(std::string_view text) {
    std::vector<Line> lines;
    std::size_t begin = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\n') continue;
        const std::size_t end = i > begin && text[i - 1] == '\r' ? i - 1 : i;
        lines.push_back({begin, end});
        begin = i + 1;
    }
    lines.push_back({begin, text.size()});
    return lines;
}

[[nodiscard]] inline bool scalar_boundary(std::string_view text, std::size_t offset) noexcept {
    return offset <= text.size() &&
           (offset == text.size() || !detail::is_utf8_continuation_char(text[offset]));
}

[[nodiscard]] inline Result<SourcePosition, SourceLineError>
position_at(std::string_view text, const std::vector<Line> &lines, std::size_t offset) {
    using C = SourceLineErrorCode;
    constexpr auto op = SourceLineOperation::byte_to_position;
    if (offset > text.size()) return std::unexpected(SourceLineError(C::out_of_range, op, offset));
    if (!scalar_boundary(text, offset))
        return std::unexpected(SourceLineError(C::invalid_boundary, op, offset));
    const auto it = std::upper_bound(lines.begin(), lines.end(), offset,
        [](std::size_t value, const Line &line) { return value < line.begin; });
    const std::size_t line = static_cast<std::size_t>(it - lines.begin() - 1);
    const auto &entry = lines[line];
    if (offset > entry.end)
        return std::unexpected(SourceLineError(C::invalid_boundary, op, offset));
    std::size_t units = 0;
    for (std::size_t i = entry.begin; i < offset;) {
        const auto scalar = unicode_detail::decode(text, i);
        units += scalar.value > 0xffff ? 2u : 1u;
        i += scalar.byte_size;
    }
    return SourcePosition{line, units};
}

[[nodiscard]] inline Result<std::size_t, SourceLineError>
byte_at(std::string_view text, const std::vector<Line> &lines, SourcePosition position) {
    using C = SourceLineErrorCode;
    constexpr auto op = SourceLineOperation::position_to_byte;
    if (position.line >= lines.size())
        return std::unexpected(SourceLineError(C::out_of_range, op, position.line));
    const auto &entry = lines[position.line];
    std::size_t i = entry.begin;
    std::size_t units = 0;
    while (i < entry.end && units < position.character) {
        const auto scalar = unicode_detail::decode(text, i);
        const std::size_t width = scalar.value > 0xffff ? 2u : 1u;
        if (position.character - units < width)
            return std::unexpected(SourceLineError(C::invalid_boundary, op, position.character));
        units += width;
        i += scalar.byte_size;
    }
    if (units != position.character)
        return std::unexpected(SourceLineError(C::out_of_range, op, position.character));
    return i;
}

[[nodiscard]] inline Result<TextView, SourceLineError>
line_text(std::string_view text, const std::vector<Line> &lines, std::size_t line) {
    if (line >= lines.size())
        return std::unexpected(SourceLineError(SourceLineErrorCode::out_of_range,
                                              SourceLineOperation::line_text, line));
    const auto &entry = lines[line];
    auto view = TextView::check(text.substr(entry.begin, entry.end - entry.begin));
    return *view; // The indexed text and both slice boundaries are valid UTF-8.
}

} // namespace source_line_detail

class SourceLineIndex;

// Borrows validated text. The caller must keep its bytes alive and unchanged
// for the lifetime of this index and any views obtained from it.
class SourceLineIndexView {
    TextView text_;
    std::vector<source_line_detail::Line> lines_;

  public:
    explicit SourceLineIndexView(TextView text)
        : text_(text), lines_(source_line_detail::make_lines(text.utf8())) {}

    [[nodiscard]] TextView text() const noexcept { return text_; }
    [[nodiscard]] std::size_t byte_size() const noexcept { return text_.byte_size(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }
    [[nodiscard]] Result<SourcePosition, SourceLineError> position_at(std::size_t offset) const {
        return source_line_detail::position_at(text_.utf8(), lines_, offset);
    }
    [[nodiscard]] Result<std::size_t, SourceLineError> byte_at(SourcePosition position) const {
        return source_line_detail::byte_at(text_.utf8(), lines_, position);
    }
    [[nodiscard]] Result<TextView, SourceLineError> line_text(std::size_t line) const {
        return source_line_detail::line_text(text_.utf8(), lines_, line);
    }
    [[nodiscard]] Result<SourceLineIndex, SourceLineError>
    updated(std::size_t begin, std::size_t end, TextView replacement) const;
};

// Owns its bytes and line offsets. Copies have independent storage. Views
// returned by this object are invalidated by assignment, move or destruction.
class SourceLineIndex {
    std::string text_;
    std::vector<source_line_detail::Line> lines_;

  public:
    SourceLineIndex() : lines_(source_line_detail::make_lines({})) {}
    explicit SourceLineIndex(TextView text)
        : text_(text.utf8()), lines_(source_line_detail::make_lines(text_)) {}
    SourceLineIndex(const SourceLineIndex &) = default;
    // Copy-and-swap keeps the text and its offsets together if allocation fails.
    SourceLineIndex &operator=(const SourceLineIndex &other) {
        if (this != &other) {
            SourceLineIndex copy(other);
            swap(copy);
        }
        return *this;
    }
    // Leave moved-from indexes usable as empty indexes.
    SourceLineIndex(SourceLineIndex &&other) : SourceLineIndex() { swap(other); }
    SourceLineIndex &operator=(SourceLineIndex &&other) {
        if (this != &other) {
            SourceLineIndex moved(std::move(other));
            swap(moved);
        }
        return *this;
    }
    void swap(SourceLineIndex &other) noexcept {
        text_.swap(other.text_);
        lines_.swap(other.lines_);
    }

    [[nodiscard]] static Result<SourceLineIndex, SourceLineError> from_utf8(std::string_view text) {
        auto checked = TextView::check(text);
        if (!checked)
            return std::unexpected(SourceLineError(SourceLineErrorCode::invalid_utf8,
                SourceLineOperation::create, checked.error().byte_offset()));
        return SourceLineIndex(*checked);
    }
    [[nodiscard]] TextView text() const noexcept { return *TextView::check(std::string_view(text_)); }
    [[nodiscard]] std::size_t byte_size() const noexcept { return text_.size(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }
    [[nodiscard]] Result<SourcePosition, SourceLineError> position_at(std::size_t offset) const {
        return source_line_detail::position_at(text_, lines_, offset);
    }
    [[nodiscard]] Result<std::size_t, SourceLineError> byte_at(SourcePosition position) const {
        return source_line_detail::byte_at(text_, lines_, position);
    }
    [[nodiscard]] Result<TextView, SourceLineError> line_text(std::size_t line) const {
        return source_line_detail::line_text(text_, lines_, line);
    }

    // Replace the half-open byte range [begin, end). Scalar boundaries are
    // required; splitting CRLF is permitted for edits. The original is unchanged.
    [[nodiscard]] Result<SourceLineIndex, SourceLineError>
    updated(std::size_t begin, std::size_t end, TextView replacement) const {
        using C = SourceLineErrorCode;
        constexpr auto op = SourceLineOperation::update;
        if (begin > text_.size()) return std::unexpected(SourceLineError(C::out_of_range, op, begin));
        if (end < begin || end > text_.size())
            return std::unexpected(SourceLineError(C::out_of_range, op, end));
        if (!source_line_detail::scalar_boundary(text_, begin))
            return std::unexpected(SourceLineError(C::invalid_boundary, op, begin));
        if (!source_line_detail::scalar_boundary(text_, end))
            return std::unexpected(SourceLineError(C::invalid_boundary, op, end));
        std::string next;
        const std::size_t retained = text_.size() - (end - begin);
        if (replacement.byte_size() > next.max_size() - retained)
            return std::unexpected(SourceLineError(C::size_overflow, op, replacement.byte_size()));
        next.reserve(retained + replacement.byte_size());
        next.append(text_, 0, begin);
        next.append(replacement.utf8());
        next.append(text_, end, std::string::npos);
        // next is valid UTF-8 because all three pieces have scalar boundaries.
        return SourceLineIndex(*TextView::check(std::string_view(next)));
    }
};

inline Result<SourceLineIndex, SourceLineError>
SourceLineIndexView::updated(std::size_t begin, std::size_t end, TextView replacement) const {
    return SourceLineIndex(text_).updated(begin, end, replacement);
}

} // namespace cx
