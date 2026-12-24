#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "buffer.hpp"
#include "owned_text.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace cx {

enum class Base64Alphabet : std::uint8_t { standard, url_safe };
enum class Base64Padding : std::uint8_t { required, forbidden, optional };
enum class HexCase : std::uint8_t { lower, upper };

enum class EncodingErrorKind : std::uint8_t {
    invalid_character,
    invalid_padding,
    invalid_length,
    noncanonical_bits,
    output_limit,
    size_overflow,
};

class EncodingError {
    EncodingErrorKind kind_;
    std::size_t offset_;

  public:
    EncodingError() = delete;
    constexpr EncodingError(EncodingErrorKind kind, std::size_t offset) noexcept
        : kind_(kind), offset_(offset) {}
    [[nodiscard]] constexpr EncodingErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return offset_; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case EncodingErrorKind::invalid_character: return "cx.encoding.invalid_character";
        case EncodingErrorKind::invalid_padding: return "cx.encoding.invalid_padding";
        case EncodingErrorKind::invalid_length: return "cx.encoding.invalid_length";
        case EncodingErrorKind::noncanonical_bits: return "cx.encoding.noncanonical_bits";
        case EncodingErrorKind::output_limit: return "cx.encoding.output_limit";
        case EncodingErrorKind::size_overflow: return "cx.encoding.size_overflow";
        }
        return "cx.encoding.unknown";
    }
    constexpr bool operator==(const EncodingError &) const noexcept = default;
};

namespace encoding_detail {

inline constexpr std::size_t unlimited = std::numeric_limits<std::size_t>::max();

[[nodiscard]] constexpr std::string_view alphabet(Base64Alphabet a) noexcept {
    return a == Base64Alphabet::url_safe
        ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
        : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

[[nodiscard]] constexpr int base64_value(char c, Base64Alphabet a) noexcept {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == (a == Base64Alphabet::url_safe ? '-' : '+')) return 62;
    if (c == (a == Base64Alphabet::url_safe ? '_' : '/')) return 63;
    return -1;
}

[[nodiscard]] constexpr int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

[[nodiscard]] inline Result<Text, EncodingError> ascii_text(std::string value) {
    auto text = Text::from_utf8(std::string_view(value));
    if (!text) return std::unexpected(EncodingError(EncodingErrorKind::invalid_character,
                                                   text.error().byte_offset()));
    return std::move(*text);
}

} // namespace encoding_detail

// Limits count output bytes. Errors carry input byte offsets; an offset equal to
// input length denotes an incomplete input. Encoding treats optional as padded.
[[nodiscard]] inline Result<Text, EncodingError>
base64_encode(Bytes input, Base64Alphabet alphabet = Base64Alphabet::standard,
              Base64Padding padding = Base64Padding::required,
              std::size_t max_output = encoding_detail::unlimited) {
    const std::size_t groups = input.size() / 3;
    const std::size_t rem = input.size() % 3;
    const std::size_t tail = rem == 0 ? 0 : (padding == Base64Padding::forbidden ? rem + 1 : 4);
    if (groups > (encoding_detail::unlimited - tail) / 4)
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    const std::size_t size = groups * 4 + tail;
    if (size > max_output)
        return std::unexpected(EncodingError(EncodingErrorKind::output_limit, 0));
    std::string out;
    if (size > out.max_size())
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    out.reserve(size);
    const auto chars = encoding_detail::alphabet(alphabet);
    for (std::size_t i = 0; i < input.size();) {
        const std::size_t count = input.size() - i < 3 ? input.size() - i : 3;
        const unsigned a = std::to_integer<unsigned char>(input[i]);
        const unsigned b = count > 1 ? std::to_integer<unsigned char>(input[i + 1]) : 0;
        const unsigned c = count > 2 ? std::to_integer<unsigned char>(input[i + 2]) : 0;
        out.push_back(chars[a >> 2]);
        out.push_back(chars[((a & 3u) << 4) | (b >> 4)]);
        if (count > 1) out.push_back(chars[((b & 15u) << 2) | (c >> 6)]);
        else if (padding != Base64Padding::forbidden) out.push_back('=');
        if (count > 2) out.push_back(chars[c & 63u]);
        else if (padding != Base64Padding::forbidden) out.push_back('=');
        i += count;
    }
    return encoding_detail::ascii_text(std::move(out));
}

// Strict decoding rejects whitespace, mixed alphabets, misplaced padding and
// nonzero unused bits. Optional accepts either complete padding or none.
[[nodiscard]] inline Result<Buffer, EncodingError>
base64_decode(TextView input, Base64Alphabet alphabet = Base64Alphabet::standard,
              Base64Padding padding = Base64Padding::required,
              std::size_t max_output = encoding_detail::unlimited) {
    const auto s = input.utf8();
    std::size_t data = 0;
    while (data < s.size() && s[data] != '=') {
        if (encoding_detail::base64_value(s[data], alphabet) < 0)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_character, data));
        ++data;
    }
    if (data < s.size()) {
        if (padding == Base64Padding::forbidden || data % 4 < 2)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_padding, data));
        const std::size_t needed = 4 - data % 4;
        for (std::size_t i = data; i < s.size(); ++i) {
            if (i - data >= needed || s[i] != '=')
                return std::unexpected(EncodingError(EncodingErrorKind::invalid_padding, i));
        }
        if (s.size() - data != needed)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_padding, s.size()));
    } else {
        if (data % 4 == 1)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_length, data));
        if (padding == Base64Padding::required && data % 4 != 0)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_padding, data));
    }
    const std::size_t rem = data % 4;
    if (rem == 2 || rem == 3) {
        const int last = encoding_detail::base64_value(s[data - 1], alphabet);
        if ((last & (rem == 2 ? 15 : 3)) != 0)
            return std::unexpected(EncodingError(EncodingErrorKind::noncanonical_bits, data - 1));
    }
    const std::size_t size = (data / 4) * 3 + (rem == 0 ? 0 : rem - 1);
    if (size > max_output)
        return std::unexpected(EncodingError(EncodingErrorKind::output_limit, 0));
    if (size > std::vector<std::byte>{}.max_size())
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    Buffer out = Buffer::with_size(size);
    auto bytes = out.bytes();
    std::size_t pos = 0;
    unsigned acc = 0;
    unsigned bits = 0;
    for (std::size_t i = 0; i < data; ++i) {
        acc = (acc << 6) | static_cast<unsigned>(encoding_detail::base64_value(s[i], alphabet));
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes[pos++] = static_cast<std::byte>((acc >> bits) & 255u);
        }
    }
    return out;
}

[[nodiscard]] inline Result<Text, EncodingError>
hex_encode(Bytes input, HexCase letter_case = HexCase::lower,
           std::size_t max_output = encoding_detail::unlimited) {
    if (input.size() > encoding_detail::unlimited / 2)
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    const std::size_t size = input.size() * 2;
    if (size > max_output)
        return std::unexpected(EncodingError(EncodingErrorKind::output_limit, 0));
    std::string out;
    if (size > out.max_size())
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    out.reserve(size);
    const std::string_view digits = letter_case == HexCase::upper
        ? "0123456789ABCDEF" : "0123456789abcdef";
    for (std::byte b : input) {
        const unsigned value = std::to_integer<unsigned char>(b);
        out.push_back(digits[value >> 4]);
        out.push_back(digits[value & 15u]);
    }
    return encoding_detail::ascii_text(std::move(out));
}

// Hex accepts both letter cases and requires complete pairs without separators.
[[nodiscard]] inline Result<Buffer, EncodingError>
hex_decode(TextView input, std::size_t max_output = encoding_detail::unlimited) {
    const auto s = input.utf8();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (encoding_detail::hex_value(s[i]) < 0)
            return std::unexpected(EncodingError(EncodingErrorKind::invalid_character, i));
    }
    if (s.size() % 2 != 0)
        return std::unexpected(EncodingError(EncodingErrorKind::invalid_length, s.size()));
    const std::size_t size = s.size() / 2;
    if (size > max_output)
        return std::unexpected(EncodingError(EncodingErrorKind::output_limit, 0));
    if (size > std::vector<std::byte>{}.max_size())
        return std::unexpected(EncodingError(EncodingErrorKind::size_overflow, 0));
    Buffer out = Buffer::with_size(size);
    auto bytes = out.bytes();
    for (std::size_t i = 0; i < size; ++i) {
        const int hi = encoding_detail::hex_value(s[i * 2]);
        const int lo = encoding_detail::hex_value(s[i * 2 + 1]);
        bytes[i] = static_cast<std::byte>((hi << 4) | lo);
    }
    return out;
}

[[nodiscard]] inline Result<Buffer, EncodingError>
base64_decode(const Text &input, Base64Alphabet alphabet = Base64Alphabet::standard,
              Base64Padding padding = Base64Padding::required,
              std::size_t max_output = encoding_detail::unlimited) {
    auto view = input.view();
    if (!view) return std::unexpected(EncodingError(EncodingErrorKind::invalid_character,
                                                   view.error().byte_offset()));
    return base64_decode(*view, alphabet, padding, max_output);
}

[[nodiscard]] inline Result<Buffer, EncodingError>
hex_decode(const Text &input, std::size_t max_output = encoding_detail::unlimited) {
    auto view = input.view();
    if (!view) return std::unexpected(EncodingError(EncodingErrorKind::invalid_character,
                                                   view.error().byte_offset()));
    return hex_decode(*view, max_output);
}

[[nodiscard]] inline Result<Text, EncodingError>
base64_encode(const Buffer &input, Base64Alphabet alphabet = Base64Alphabet::standard,
              Base64Padding padding = Base64Padding::required,
              std::size_t max_output = encoding_detail::unlimited) {
    return base64_encode(input.bytes(), alphabet, padding, max_output);
}

[[nodiscard]] inline Result<Text, EncodingError>
hex_encode(const Buffer &input, HexCase letter_case = HexCase::lower,
           std::size_t max_output = encoding_detail::unlimited) {
    return hex_encode(input.bytes(), letter_case, max_output);
}

} // namespace cx
