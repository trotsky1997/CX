#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"
#include "text_line_map.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace cx {

// Explicit separator policy when joining selected lines.
// `preserve` keeps each line's original source terminator (LF or CRLF) when
// joining lines; if a line with LineTerminator::none (an EOF line without a
// trailing newline) precedes another line in a reordered or repeated selection,
// `preserve` falls back to LF so distinct lines do not merge.
enum class NewlinePolicy : std::uint8_t {
    preserve,
    lf,
    crlf,
};

enum class LineTerminator : std::uint8_t {
    none,
    lf,
    crlf,
};

// Controls whether a non-empty position/byte range ending at column 0 of a
// subsequent line excludes that trailing line or includes it.
enum class LineRangePolicy : std::uint8_t {
    exclusive_trailing_column_zero,
    inclusive_end_line,
};

// Half-open UTF-8 byte range [begin, end).
struct TextByteRange {
    std::size_t begin{};
    std::size_t end{};

    [[nodiscard]] constexpr std::size_t size() const noexcept {
        return end >= begin ? end - begin : 0;
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return begin == end; }
    constexpr bool operator==(const TextByteRange &) const noexcept = default;
};

// Half-open UTF-16 SourcePosition range [start, end).
struct TextSourceRange {
    SourcePosition start{};
    SourcePosition end{};

    [[nodiscard]] constexpr bool empty() const noexcept { return start == end; }
    constexpr bool operator==(const TextSourceRange &) const noexcept = default;
};

// Half-open zero-based line index range [begin_line, end_line).
struct LineIndexRange {
    std::size_t begin_line{};
    std::size_t end_line{};

    [[nodiscard]] constexpr std::size_t count() const noexcept {
        return end_line >= begin_line ? end_line - begin_line : 0;
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return begin_line == end_line; }
    constexpr bool operator==(const LineIndexRange &) const noexcept = default;
};

// An owned selected line along with its exact source byte spans, UTF-16
// content length, and original line terminator.
struct SelectedLine {
    std::size_t line{};
    TextByteRange content_bytes{};
    TextByteRange full_bytes{};
    std::size_t utf16_length{};
    LineTerminator terminator{LineTerminator::none};
    Text text{};

    bool operator==(const SelectedLine &) const noexcept = default;
};

// An owned extracted text slice paired with its validated UTF-8 byte range
// and UTF-16 SourcePosition range.
struct ExtractedTextRange {
    TextByteRange bytes{};
    TextSourceRange positions{};
    Text text{};

    bool operator==(const ExtractedTextRange &) const noexcept = default;
};

enum class TextLineSelectionErrorCode : std::uint8_t {
    line_out_of_range,
    offset_out_of_range,
    column_out_of_range,
    invalid_utf8_boundary,
    inside_crlf,
    inside_surrogate_pair,
    invalid_range,
    invalid_newline_policy,
    invalid_line_range_policy,
    size_overflow,
};

enum class TextLineSelectionOperation : std::uint8_t {
    line_selection,
    range_extraction,
    byte_to_position,
    position_to_byte,
    join_lines,
};

struct TextLineSelectionError {
    TextLineSelectionErrorCode code{};
    TextLineSelectionOperation operation{};
    std::size_t offset{};
    std::size_t line{};

    constexpr bool operator==(const TextLineSelectionError &) const noexcept = default;
};

// Owns a sequence of selected lines extracted from a TextLineMap.
class TextLineSelection {
    std::vector<SelectedLine> lines_{};

    explicit TextLineSelection(std::vector<SelectedLine> lines) noexcept
        : lines_(std::move(lines)) {}

  public:
    TextLineSelection() = default;

    [[nodiscard]] static Result<TextLineSelection, TextLineSelectionError>
    select_lines(const TextLineMap &map, LineIndexRange lines);

    [[nodiscard]] static Result<TextLineSelection, TextLineSelectionError>
    select_lines(const TextLineMap &map, std::span<const std::size_t> line_indices);

    [[nodiscard]] static Result<TextLineSelection, TextLineSelectionError>
    select_for_byte_range(
        const TextLineMap &map, TextByteRange range,
        LineRangePolicy policy = LineRangePolicy::exclusive_trailing_column_zero);

    [[nodiscard]] static Result<TextLineSelection, TextLineSelectionError>
    select_for_source_range(
        const TextLineMap &map, TextSourceRange range,
        LineRangePolicy policy = LineRangePolicy::exclusive_trailing_column_zero);

    [[nodiscard]] bool empty() const noexcept { return lines_.empty(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }

    [[nodiscard]] std::span<const SelectedLine> lines() const & noexcept { return lines_; }
    void lines() && = delete;
    void lines() const && = delete;

    [[nodiscard]] Result<SelectedLine, TextLineSelectionError> line_at(std::size_t index) const;
    [[nodiscard]] Result<Text, TextLineSelectionError> join(NewlinePolicy policy) const;

    [[nodiscard]] bool operator==(const TextLineSelection &) const = default;
};

// Validate a UTF-8 byte range (including CRLF and UTF-8 scalar boundaries) and
// convert it to UTF-16 SourcePositions.
[[nodiscard]] Result<TextSourceRange, TextLineSelectionError>
resolve_source_range(const TextLineMap &map, TextByteRange range);

// Validate a UTF-16 SourcePosition range (including surrogate pairs and line/column
// bounds) and convert it to UTF-8 byte offsets.
[[nodiscard]] Result<TextByteRange, TextLineSelectionError>
resolve_byte_range(const TextLineMap &map, TextSourceRange range);

// Extract an owned text slice and resolved coordinates for a validated byte range.
[[nodiscard]] Result<ExtractedTextRange, TextLineSelectionError>
extract_range(const TextLineMap &map, TextByteRange range);

// Extract an owned text slice and resolved coordinates for a validated UTF-16 range.
[[nodiscard]] Result<ExtractedTextRange, TextLineSelectionError>
extract_range(const TextLineMap &map, TextSourceRange range);

// Convenience overloads returning only the owned extracted Text.
[[nodiscard]] Result<Text, TextLineSelectionError>
extract_text(const TextLineMap &map, TextByteRange range);

[[nodiscard]] Result<Text, TextLineSelectionError>
extract_text(const TextLineMap &map, TextSourceRange range);

// Join selected lines from a TextLineMap or SelectedLine span with an explicit
// newline policy, returning owned Text.
[[nodiscard]] Result<Text, TextLineSelectionError>
join_lines(const TextLineMap &map, LineIndexRange lines, NewlinePolicy policy);

[[nodiscard]] Result<Text, TextLineSelectionError>
join_lines(const TextLineMap &map, std::span<const std::size_t> line_indices,
           NewlinePolicy policy);

[[nodiscard]] Result<Text, TextLineSelectionError>
join_lines(std::span<const SelectedLine> lines, NewlinePolicy policy);

} // namespace cx
