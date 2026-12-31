// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <string_view>

namespace cx::detail {

[[nodiscard]] constexpr bool is_utf8_continuation(unsigned char b) noexcept {
    return (b & 0xC0u) == 0x80u;
}

[[nodiscard]] constexpr bool is_utf8_continuation_char(char c) noexcept {
    return is_utf8_continuation(static_cast<unsigned char>(c));
}

// Strict RFC 3629 / Unicode scalar value UTF-8 validation.
// Returns input.size() when valid; otherwise returns the starting byte offset
// of the first invalid or truncated UTF-8 sequence (equivalently, the length
// of the longest valid UTF-8 prefix).
[[nodiscard]] constexpr std::size_t find_first_invalid_utf8(std::string_view input) noexcept {
    const std::size_t n = input.size();
    std::size_t i = 0;
    while (i < n) {
        const auto b0 = static_cast<unsigned char>(input[i]);
        if (b0 <= 0x7Fu) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (n - i < std::size_t{2})
                return i;
            const auto b1 = static_cast<unsigned char>(input[i + std::size_t{1}]);
            if (!is_utf8_continuation(b1))
                return i;
            i += std::size_t{2};
            continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (n - i < std::size_t{3})
                return i;
            const auto b1 = static_cast<unsigned char>(input[i + std::size_t{1}]);
            const auto b2 = static_cast<unsigned char>(input[i + std::size_t{2}]);
            if (!is_utf8_continuation(b2))
                return i;
            if (b0 == 0xE0u) {
                if (b1 < 0xA0u || b1 > 0xBFu)
                    return i;
            } else if (b0 == 0xEDu) {
                if (b1 < 0x80u || b1 > 0x9Fu)
                    return i;
            } else {
                if (!is_utf8_continuation(b1))
                    return i;
            }
            i += std::size_t{3};
            continue;
        }
        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (n - i < std::size_t{4})
                return i;
            const auto b1 = static_cast<unsigned char>(input[i + std::size_t{1}]);
            const auto b2 = static_cast<unsigned char>(input[i + std::size_t{2}]);
            const auto b3 = static_cast<unsigned char>(input[i + std::size_t{3}]);
            if (!is_utf8_continuation(b2) || !is_utf8_continuation(b3))
                return i;
            if (b0 == 0xF0u) {
                if (b1 < 0x90u || b1 > 0xBFu)
                    return i;
            } else if (b0 == 0xF4u) {
                if (b1 < 0x80u || b1 > 0x8Fu)
                    return i;
            } else {
                if (!is_utf8_continuation(b1))
                    return i;
            }
            i += std::size_t{4};
            continue;
        }
        return i;
    }
    return n;
}

} // namespace cx::detail
