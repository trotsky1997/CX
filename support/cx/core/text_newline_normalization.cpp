// SPDX-License-Identifier: Apache-2.0
#include "text_newline_normalization.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace cx {

TextNewlineNormalization::TextNewlineNormalization(
    TextLineIndex source, Text normalized, std::vector<std::size_t> offsets)
    : source_(std::move(source)), normalized_(std::move(normalized)),
      source_offsets_(std::move(offsets)) {}

Result<TextNewlineNormalization, TextError>
TextNewlineNormalization::create(TextView source) {
    TextLineIndex index(source);
    const std::string_view bytes = index.utf8();
    std::string output;
    std::vector<std::size_t> offsets;
    output.reserve(bytes.size());
    offsets.reserve(bytes.size());
    offsets.push_back(0);

    std::size_t i = 0;
    while (i < bytes.size()) {
        const char c = bytes[i++];
        if (c == '\r') {
            if (i < bytes.size() && bytes[i] == '\n')
                ++i;
            output.push_back('\n');
        } else {
            output.push_back(c);
        }
        offsets.push_back(i);
    }

    auto normalized = Text::from_utf8(std::string_view(output));
    if (!normalized)
        return std::unexpected(normalized.error());
    return TextNewlineNormalization(std::move(index), std::move(*normalized), std::move(offsets));
}

Result<std::size_t, NewlineOffsetError>
TextNewlineNormalization::source_offset(std::size_t offset) const {
    if (offset > normalized_.byte_size())
        return std::unexpected(NewlineOffsetError{NewlineOffsetErrorCode::offset_out_of_range, offset});
    const auto bytes = normalized_.utf8();
    if (offset < bytes.size() && detail::is_utf8_continuation_char(bytes[offset]))
        return std::unexpected(NewlineOffsetError{NewlineOffsetErrorCode::invalid_utf8_boundary, offset});
    return source_offsets_[offset];
}

Result<std::size_t, NewlineOffsetError>
TextNewlineNormalization::normalized_offset(std::size_t offset) const {
    const auto bytes = source_.utf8();
    if (offset > bytes.size())
        return std::unexpected(NewlineOffsetError{NewlineOffsetErrorCode::offset_out_of_range, offset});
    if (offset < bytes.size() && detail::is_utf8_continuation_char(bytes[offset]))
        return std::unexpected(NewlineOffsetError{NewlineOffsetErrorCode::invalid_utf8_boundary, offset});
    if (offset > 0 && offset < bytes.size() && bytes[offset - 1] == '\r' && bytes[offset] == '\n')
        return std::unexpected(NewlineOffsetError{NewlineOffsetErrorCode::inside_crlf, offset});
    const auto it = std::lower_bound(source_offsets_.begin(), source_offsets_.end(), offset);
    return static_cast<std::size_t>(it - source_offsets_.begin());
}

} // namespace cx
