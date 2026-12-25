#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace cx {

enum class UnicodeErrorCode : std::uint8_t {
    out_of_range,
    invalid_boundary,
    invalid_encoding,
    size_overflow,
};

enum class UnicodeOperation : std::uint8_t {
    none,
    scalar_at,
    codepoint_to_byte,
    byte_to_codepoint,
    utf16_to_byte,
    byte_to_utf16,
    text_from_utf16,
    text_from_utf32,
};

// Offset always names the relevant byte or source code-unit position.
class UnicodeError {
    UnicodeErrorCode kind_;
    UnicodeOperation operation_;
    std::size_t offset_;

  public:
    UnicodeError() = delete;
    constexpr UnicodeError(UnicodeErrorCode kind, UnicodeOperation operation,
                           std::size_t offset) noexcept
        : kind_(kind), operation_(operation), offset_(offset) {}

    [[nodiscard]] static constexpr UnicodeError out_of_range(
        UnicodeOperation op, std::size_t offset) noexcept {
        return {UnicodeErrorCode::out_of_range, op, offset};
    }
    [[nodiscard]] static constexpr UnicodeError invalid_boundary(
        UnicodeOperation op, std::size_t offset) noexcept {
        return {UnicodeErrorCode::invalid_boundary, op, offset};
    }
    [[nodiscard]] static constexpr UnicodeError invalid_encoding(
        UnicodeOperation op, std::size_t offset) noexcept {
        return {UnicodeErrorCode::invalid_encoding, op, offset};
    }
    [[nodiscard]] static constexpr UnicodeError size_overflow(
        UnicodeOperation op, std::size_t offset) noexcept {
        return {UnicodeErrorCode::size_overflow, op, offset};
    }
    [[nodiscard]] constexpr UnicodeErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr UnicodeOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::size_t offset() const noexcept { return offset_; }
    constexpr bool operator==(const UnicodeError &) const noexcept = default;
};

struct UnicodeScalar {
    char32_t value{};
    std::size_t byte_offset{};
    std::size_t byte_size{};
    constexpr bool operator==(const UnicodeScalar &) const noexcept = default;
};

namespace unicode_detail {
[[nodiscard]] constexpr UnicodeScalar decode(std::string_view s, std::size_t i) noexcept {
    const auto b0 = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0;
    std::size_t n = 1;
    if (b0 <= 0x7Fu) cp = b0;
    else if (b0 <= 0xDFu) {
        n = 2; cp = ((b0 & 0x1Fu) << 6u) |
             (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
    } else if (b0 <= 0xEFu) {
        n = 3; cp = ((b0 & 0x0Fu) << 12u) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6u) |
             (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
    } else {
        n = 4; cp = ((b0 & 0x07u) << 18u) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12u) |
             ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6u) |
             (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
    }
    return {static_cast<char32_t>(cp), i, n};
}
[[nodiscard]] constexpr std::size_t utf8_width(std::uint32_t cp) noexcept {
    return cp <= 0x7Fu ? 1u : cp <= 0x7FFu ? 2u : cp <= 0xFFFFu ? 3u : 4u;
}
} // namespace unicode_detail

class UnicodeRange {
    TextView text_;
  public:
    class iterator {
        std::string_view bytes_{};
        std::size_t offset_{};
      public:
        using value_type = UnicodeScalar;
        using difference_type = std::ptrdiff_t;
        using iterator_category = std::forward_iterator_tag;
        constexpr iterator() noexcept = default;
        constexpr iterator(std::string_view bytes, std::size_t offset) noexcept
            : bytes_(bytes), offset_(offset) {}
        [[nodiscard]] constexpr UnicodeScalar operator*() const noexcept {
            return unicode_detail::decode(bytes_, offset_);
        }
        constexpr iterator &operator++() noexcept {
            if (offset_ < bytes_.size()) offset_ += unicode_detail::decode(bytes_, offset_).byte_size;
            return *this;
        }
        constexpr iterator operator++(int) noexcept { auto old = *this; ++*this; return old; }
        constexpr bool operator==(const iterator &) const noexcept = default;
    };
    constexpr explicit UnicodeRange(TextView text) noexcept : text_(text) {}
    [[nodiscard]] constexpr iterator begin() const noexcept { return {text_.utf8(), 0}; }
    [[nodiscard]] constexpr iterator end() const noexcept { return {text_.utf8(), text_.byte_size()}; }
};

[[nodiscard]] constexpr UnicodeRange scalars(TextView text) noexcept { return UnicodeRange(text); }

[[nodiscard]] constexpr Result<UnicodeScalar, UnicodeError>
scalar_at(TextView text, std::size_t index) noexcept {
    std::size_t i = 0;
    while (i < text.byte_size() && index != 0) {
        i += unicode_detail::decode(text.utf8(), i).byte_size;
        --index;
    }
    if (i == text.byte_size())
        return std::unexpected(UnicodeError::out_of_range(UnicodeOperation::scalar_at, i));
    return unicode_detail::decode(text.utf8(), i);
}

[[nodiscard]] constexpr Result<std::size_t, UnicodeError>
codepoint_to_byte_offset(TextView text, std::size_t index) noexcept {
    std::size_t i = 0;
    while (i < text.byte_size() && index != 0) {
        i += unicode_detail::decode(text.utf8(), i).byte_size;
        --index;
    }
    if (index != 0) return std::unexpected(UnicodeError::out_of_range(UnicodeOperation::codepoint_to_byte, text.byte_size()));
    return i;
}

[[nodiscard]] constexpr Result<std::size_t, UnicodeError>
byte_to_codepoint_index(TextView text, std::size_t offset) noexcept {
    if (offset > text.byte_size()) return std::unexpected(UnicodeError::out_of_range(UnicodeOperation::byte_to_codepoint, text.byte_size()));
    std::size_t i = 0, count = 0;
    while (i < offset) {
        if (static_cast<unsigned char>(text.utf8()[i]) >= 0x80u &&
            static_cast<unsigned char>(text.utf8()[i]) <= 0xBFu)
            return std::unexpected(UnicodeError::invalid_boundary(UnicodeOperation::byte_to_codepoint, i));
        i += unicode_detail::decode(text.utf8(), i).byte_size;
        ++count;
    }
    if (i != offset) return std::unexpected(UnicodeError::invalid_boundary(UnicodeOperation::byte_to_codepoint, offset));
    return count;
}

[[nodiscard]] constexpr Result<std::size_t, UnicodeError>
utf16_to_byte_offset(TextView text, std::size_t units) noexcept {
    std::size_t i = 0, used = 0;
    while (i < text.byte_size() && used < units) {
        const auto s = unicode_detail::decode(text.utf8(), i);
        const std::size_t width = s.value > 0xFFFF ? 2u : 1u;
        if (units - used < width) return std::unexpected(UnicodeError::invalid_boundary(UnicodeOperation::utf16_to_byte, units));
        used += width; i += s.byte_size;
    }
    if (used != units) return std::unexpected(UnicodeError::out_of_range(UnicodeOperation::utf16_to_byte, units));
    return i;
}

[[nodiscard]] constexpr Result<std::size_t, UnicodeError>
byte_to_utf16_offset(TextView text, std::size_t offset) noexcept {
    auto index = byte_to_codepoint_index(text, offset);
    if (!index) return std::unexpected(UnicodeError(index.error().kind(), UnicodeOperation::byte_to_utf16, index.error().offset()));
    std::size_t units = 0;
    for (std::size_t i = 0; i < offset;) {
        const auto s = unicode_detail::decode(text.utf8(), i);
        units += s.value > 0xFFFF ? 2u : 1u; i += s.byte_size;
    }
    return units;
}

[[nodiscard]] inline Result<Text, UnicodeError> text_from_utf16(std::u16string_view input) {
    std::string out;
    if (input.size() > out.max_size() / 3u)
        return std::unexpected(UnicodeError::size_overflow(UnicodeOperation::text_from_utf16, input.size()));
    out.reserve(input.size() * 3u);
    for (std::size_t i = 0; i < input.size();) {
        const auto u = static_cast<std::uint32_t>(input[i]);
        std::uint32_t cp = u;
        if (u >= 0xD800u && u <= 0xDBFFu) {
            if (input.size() - i < 2 || input[i + 1] < 0xDC00u || input[i + 1] > 0xDFFFu)
                return std::unexpected(UnicodeError::invalid_encoding(UnicodeOperation::text_from_utf16, i));
            cp = 0x10000u + ((u - 0xD800u) << 10u) + (static_cast<std::uint32_t>(input[i + 1]) - 0xDC00u);
            i += 2;
        } else {
            if (u >= 0xDC00u && u <= 0xDFFFu)
                return std::unexpected(UnicodeError::invalid_encoding(UnicodeOperation::text_from_utf16, i));
            ++i;
        }
        const auto n = unicode_detail::utf8_width(cp);
        if (n == 1) out.push_back(static_cast<char>(cp));
        else if (n == 2) { out.push_back(static_cast<char>(0xC0u | (cp >> 6u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
        else if (n == 3) { out.push_back(static_cast<char>(0xE0u | (cp >> 12u))); out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 63u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
        else { out.push_back(static_cast<char>(0xF0u | (cp >> 18u))); out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 63u))); out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 63u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
    }
    auto text = Text::from_utf8(std::string_view(out));
    return std::move(*text);
}

[[nodiscard]] inline Result<Text, UnicodeError> text_from_utf32(std::u32string_view input) {
    std::string out;
    if (input.size() > out.max_size() / 4u)
        return std::unexpected(UnicodeError::size_overflow(UnicodeOperation::text_from_utf32, input.size()));
    out.reserve(input.size() * 4u);
    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto cp = static_cast<std::uint32_t>(input[i]);
        if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
            return std::unexpected(UnicodeError::invalid_encoding(UnicodeOperation::text_from_utf32, i));
        const auto n = unicode_detail::utf8_width(cp);
        if (n == 1) out.push_back(static_cast<char>(cp));
        else if (n == 2) { out.push_back(static_cast<char>(0xC0u | (cp >> 6u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
        else if (n == 3) { out.push_back(static_cast<char>(0xE0u | (cp >> 12u))); out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 63u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
        else { out.push_back(static_cast<char>(0xF0u | (cp >> 18u))); out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 63u))); out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 63u))); out.push_back(static_cast<char>(0x80u | (cp & 63u))); }
    }
    auto text = Text::from_utf8(std::string_view(out));
    return std::move(*text);
}

// Arrays preserve embedded zero code units, excluding only a final terminator.
template <std::size_t N>
[[nodiscard]] inline Result<Text, UnicodeError> text_from_utf16(const char16_t (&input)[N]) {
    const auto size = N && input[N - 1] == 0 ? N - 1 : N;
    return text_from_utf16(std::u16string_view(input, size));
}
template <std::size_t N>
[[nodiscard]] inline Result<Text, UnicodeError> text_from_utf32(const char32_t (&input)[N]) {
    const auto size = N && input[N - 1] == 0 ? N - 1 : N;
    return text_from_utf32(std::u32string_view(input, size));
}

[[nodiscard]] inline Result<std::u16string, UnicodeError> to_utf16(const TextView text) {
    std::u16string out;
    if (text.byte_size() > out.max_size()) return std::unexpected(UnicodeError::size_overflow(UnicodeOperation::byte_to_utf16, text.byte_size()));
    out.reserve(text.byte_size());
    for (auto s : scalars(text)) {
        const auto cp = static_cast<std::uint32_t>(s.value);
        if (cp <= 0xFFFFu) out.push_back(static_cast<char16_t>(cp));
        else { const auto v = cp - 0x10000u; out.push_back(static_cast<char16_t>(0xD800u | (v >> 10u))); out.push_back(static_cast<char16_t>(0xDC00u | (v & 0x3FFu))); }
    }
    return out;
}

[[nodiscard]] inline Result<std::u32string, UnicodeError> to_utf32(const TextView text) {
    std::u32string out;
    if (text.code_points() > out.max_size()) return std::unexpected(UnicodeError::size_overflow(UnicodeOperation::byte_to_utf16, text.byte_size()));
    out.reserve(text.code_points());
    for (auto s : scalars(text)) out.push_back(s.value);
    return out;
}

} // namespace cx
