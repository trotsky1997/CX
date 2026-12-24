#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "source_line_index.hpp"

#include <cstddef>

namespace cx {

// An owning index for source text. Byte offsets are UTF-8 byte offsets;
// SourcePosition::character is measured in UTF-16 code units.
class TextLineMap {
    SourceLineIndex source_;

    explicit TextLineMap(SourceLineIndex source) : source_(std::move(source)) {}

  public:
    TextLineMap() = default;

    [[nodiscard]] static Result<TextLineMap, SourceLineError> create(TextView text);

    [[nodiscard]] std::string_view utf8() const & noexcept { return source_.text().utf8(); }
    void utf8() && = delete;
    void utf8() const && = delete;
    [[nodiscard]] TextView text() const & noexcept { return source_.text(); }
    void text() && = delete;
    void text() const && = delete;
    [[nodiscard]] std::size_t byte_size() const noexcept { return source_.byte_size(); }
    [[nodiscard]] std::size_t line_count() const noexcept { return source_.line_count(); }

    [[nodiscard]] Result<SourcePosition, SourceLineError>
    position_at(std::size_t byte_offset) const { return source_.position_at(byte_offset); }
    [[nodiscard]] Result<std::size_t, SourceLineError>
    byte_at(SourcePosition position) const { return source_.byte_at(position); }
    [[nodiscard]] Result<TextView, SourceLineError>
    line_text(std::size_t line) const & { return source_.line_text(line); }
    Result<TextView, SourceLineError> line_text(std::size_t) const && = delete;

    // Return an owning copy of the source range. Both endpoints must be valid
    // UTF-8 boundaries and the range must be ordered and within the source.
    [[nodiscard]] Result<Text, SourceLineError>
    range_text(std::size_t begin, std::size_t end) const;

    // Replace [begin, end) with validated UTF-8 text, returning a new owning
    // map. The original map remains unchanged.
    [[nodiscard]] Result<TextLineMap, SourceLineError>
    replace(std::size_t begin, std::size_t end, TextView replacement) const;
};

} // namespace cx
