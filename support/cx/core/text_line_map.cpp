// SPDX-License-Identifier: Apache-2.0
#include "text_line_map.hpp"

namespace cx {

Result<TextLineMap, SourceLineError> TextLineMap::create(TextView text) {
    return TextLineMap(SourceLineIndex(text));
}

Result<Text, SourceLineError> TextLineMap::range_text(std::size_t begin,
                                                       std::size_t end) const {
    using C = SourceLineErrorCode;
    constexpr auto operation = SourceLineOperation::line_text;
    if (begin > end || end > byte_size())
        return std::unexpected(SourceLineError(C::out_of_range, operation, begin > end ? begin : end));
    if (!source_line_detail::scalar_boundary(utf8(), begin))
        return std::unexpected(SourceLineError(C::invalid_boundary, operation, begin));
    if (!source_line_detail::scalar_boundary(utf8(), end))
        return std::unexpected(SourceLineError(C::invalid_boundary, operation, end));
    auto result = Text::from_utf8(utf8().substr(begin, end - begin));
    if (!result)
        return std::unexpected(SourceLineError(C::invalid_utf8, operation,
                                               begin + result.error().byte_offset()));
    return std::move(*result);
}

Result<TextLineMap, SourceLineError> TextLineMap::replace(std::size_t begin,
                                                           std::size_t end,
                                                           TextView replacement) const {
    auto changed = source_.updated(begin, end, replacement);
    if (!changed) return std::unexpected(changed.error());
    return TextLineMap(std::move(*changed));
}

} // namespace cx
