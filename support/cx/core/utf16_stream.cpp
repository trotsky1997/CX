// SPDX-License-Identifier: Apache-2.0
#include "utf16_stream.hpp"

#include <string>

namespace cx {

Result<void, Utf16StreamError> Utf16Stream::fail(Utf16StreamErrorCode code,
                                                  std::size_t at) {
    error_ = Utf16StreamError{code, at};
    return std::unexpected(*error_);
}

Result<void, Utf16StreamError> Utf16Stream::append_scalar(std::string &out,
                                                           char32_t cp,
                                                           std::size_t at) {
    const std::size_t width = cp <= 0x7F ? 1u : cp <= 0x7FF ? 2u : cp <= 0xFFFF ? 3u : 4u;
    if (emitted_ > limit_ || width > limit_ - emitted_)
        return fail(Utf16StreamErrorCode::output_limit, at);
    if (width == 1) out.push_back(static_cast<char>(cp));
    else if (width == 2) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (width == 3) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    emitted_ += width;
    return {};
}

Result<Text, Utf16StreamError> Utf16Stream::feed(Bytes bytes) {
    if (error_) return std::unexpected(*error_);
    if (closed_) {
        (void)fail(Utf16StreamErrorCode::closed, offset_);
        return std::unexpected(*error_);
    }
    std::string out;
    for (auto raw : bytes) {
        if (offset_ == std::numeric_limits<std::size_t>::max()) {
            (void)fail(Utf16StreamErrorCode::output_limit, offset_);
            return std::unexpected(*error_);
        }
        const auto at = offset_++;
        const auto byte = std::to_integer<unsigned char>(raw);
        if (!have_byte_) {
            first_byte_ = byte;
            first_byte_offset_ = at;
            have_byte_ = true;
            continue;
        }
        have_byte_ = false;
        const auto unit = static_cast<char16_t>(order_ == Utf16ByteOrder::little_endian
            ? first_byte_ | (static_cast<unsigned>(byte) << 8)
            : (static_cast<unsigned>(first_byte_) << 8) | byte);
        const auto unit_at = first_byte_offset_;
        if (have_high_surrogate_) {
            if (unit < 0xDC00 || unit > 0xDFFF) {
                (void)fail(Utf16StreamErrorCode::invalid_sequence, high_surrogate_offset_);
                return std::unexpected(*error_);
            }
            const char32_t cp = 0x10000 + ((high_surrogate_ - 0xD800) << 10) + (unit - 0xDC00);
            have_high_surrogate_ = false;
            auto r = append_scalar(out, cp, high_surrogate_offset_);
            if (!r) return std::unexpected(*error_);
        } else if (unit >= 0xD800 && unit <= 0xDBFF) {
            high_surrogate_ = unit;
            high_surrogate_offset_ = unit_at;
            have_high_surrogate_ = true;
        } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
            (void)fail(Utf16StreamErrorCode::invalid_sequence, unit_at);
            return std::unexpected(*error_);
        } else {
            auto r = append_scalar(out, unit, unit_at);
            if (!r) return std::unexpected(*error_);
        }
    }
    auto text = Text::from_utf8(out);
    if (!text) {
        (void)fail(Utf16StreamErrorCode::invalid_sequence, offset_);
        return std::unexpected(*error_);
    }
    return std::move(*text);
}

Result<void, Utf16StreamError> Utf16Stream::finish() {
    if (error_) return std::unexpected(*error_);
    if (closed_) return {};
    if (have_high_surrogate_) return fail(Utf16StreamErrorCode::truncated, high_surrogate_offset_);
    if (have_byte_) return fail(Utf16StreamErrorCode::truncated, first_byte_offset_);
    closed_ = true;
    return {};
}

} // namespace cx
