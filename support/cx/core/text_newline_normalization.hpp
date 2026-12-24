#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text_lines.hpp"
#include "owned_text.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace cx {

enum class NewlineOffsetErrorCode : std::uint8_t {
    offset_out_of_range,
    invalid_utf8_boundary,
    inside_crlf,
};

struct NewlineOffsetError {
    NewlineOffsetErrorCode code;
    std::size_t offset;
    constexpr bool operator==(const NewlineOffsetError &) const noexcept = default;
};

// Owns LF-normalized UTF-8 and its original source index. CRLF, LF and
// standalone CR each produce one LF. All other bytes are preserved.
// Offsets are zero-based UTF-8 byte boundaries, including EOF. The boundary
// between CR and LF in the source and UTF-8 continuation bytes are invalid.
class TextNewlineNormalization {
    TextLineIndex source_;
    Text normalized_;
    // Entry i gives the source boundary corresponding to normalized byte i.
    // Entries inside UTF-8 scalars are retained but cannot be queried.
    std::vector<std::size_t> source_offsets_;

    TextNewlineNormalization(TextLineIndex source, Text normalized,
                             std::vector<std::size_t> offsets);

  public:
    // Input is already validated by TextView. Allocation failures propagate.
    [[nodiscard]] static Result<TextNewlineNormalization, TextError> create(TextView source);

    [[nodiscard]] const TextLineIndex &source_index() const & noexcept { return source_; }
    void source_index() const && = delete;
    [[nodiscard]] const Text &text() const & noexcept { return normalized_; }
    void text() const && = delete;
    [[nodiscard]] std::size_t source_byte_size() const noexcept { return source_.byte_size(); }
    [[nodiscard]] std::size_t normalized_byte_size() const noexcept { return normalized_.byte_size(); }

    [[nodiscard]] Result<std::size_t, NewlineOffsetError>
    source_offset(std::size_t normalized_offset) const;
    [[nodiscard]] Result<std::size_t, NewlineOffsetError>
    normalized_offset(std::size_t source_offset) const;
};

} // namespace cx
