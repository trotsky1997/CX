#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text.hpp"

#include <compare>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace cx {

namespace detail {

// Strict RFC 3629 / Unicode scalar value UTF-8 validation over cx::Bytes
// using the exact same byte rules as find_first_invalid_utf8(std::string_view),
// without reinterpret_cast or pre-validation allocation.
[[nodiscard]] constexpr std::size_t find_first_invalid_utf8_bytes(Bytes input) noexcept {
    const std::size_t n = input.size();
    std::size_t i = 0;
    while (i < n) {
        const auto b0 = std::to_integer<unsigned char>(input[i]);
        if (b0 <= 0x7Fu) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (n - i < std::size_t{2})
                return i;
            const auto b1 = std::to_integer<unsigned char>(input[i + std::size_t{1}]);
            if (!is_utf8_continuation(b1))
                return i;
            i += std::size_t{2};
            continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (n - i < std::size_t{3})
                return i;
            const auto b1 = std::to_integer<unsigned char>(input[i + std::size_t{1}]);
            const auto b2 = std::to_integer<unsigned char>(input[i + std::size_t{2}]);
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
            const auto b1 = std::to_integer<unsigned char>(input[i + std::size_t{1}]);
            const auto b2 = std::to_integer<unsigned char>(input[i + std::size_t{2}]);
            const auto b3 = std::to_integer<unsigned char>(input[i + std::size_t{3}]);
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

} // namespace detail

// Owning validated UTF-8 text value.
// Privately owns std::string storage and maintains strict RFC 3629 Unicode
// scalar UTF-8 across default construction, checked factories, copy, and move.
// Result<Text, TextError> reports validation errors and does not imply noexcept:
// standard std::string allocation failures propagate as std::bad_alloc /
// std::length_error under hosted configurations.
class Text {
    std::string utf8_;

    explicit Text(std::string utf8) noexcept : utf8_(std::move(utf8)) {}

  public:
    Text() noexcept = default;
    Text(const Text &) = default;
    Text &operator=(const Text &) = default;

    // Moves explicitly empty the moved-from owner via swap so both source and
    // destination remain guaranteed valid UTF-8 without depending on
    // unspecified moved-from std::string contents.
    Text(Text &&other) noexcept : utf8_() { utf8_.swap(other.utf8_); }

    Text &operator=(Text &&other) noexcept {
        if (this != &other) {
            std::string transferred{};
            transferred.swap(other.utf8_);
            utf8_.swap(transferred);
        }
        return *this;
    }

    ~Text() = default;

    // Validate UTF-8 bytes before allocating owned storage.
    // Preserves exact bytes including embedded NUL; performs no normalization
    // or replacement.
    [[nodiscard]] static Result<Text, TextError> from_utf8(Bytes input) {
        const std::size_t invalid_at = detail::find_first_invalid_utf8_bytes(input);
        if (invalid_at != input.size())
            return std::unexpected(TextError::invalid_utf8(invalid_at));
        std::string owned;
        owned.reserve(input.size());
        for (std::byte b : input)
            owned.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));
        return Text(std::move(owned));
    }

    // Validate a UTF-8 string_view using the accepted TextView validation
    // logic before allocating owned storage.
    [[nodiscard]] static Result<Text, TextError> from_utf8(std::string_view input) {
        const std::size_t invalid_at = detail::find_first_invalid_utf8(input);
        if (invalid_at != input.size())
            return std::unexpected(TextError::invalid_utf8(invalid_at));
        return Text(std::string(input));
    }

    // Bounded arrays keep interior NUL; owning results copy before return.
    template <std::size_t N>
        requires(N > 0)
    [[nodiscard]] static Result<Text, TextError> from_utf8(const char (&input)[N]) {
        const std::size_t size = input[N - 1] == '\0' ? N - 1 : N;
        return from_utf8(std::string_view(input, size));
    }

    static void from_utf8(std::nullptr_t) = delete;

    // Lvalue-only borrowing accessors; rvalue (including const rvalue) borrows
    // are deleted to prevent dangling views of temporary owners.
    [[nodiscard]] std::string_view utf8() const & noexcept { return utf8_; }
    void utf8() && = delete;
    void utf8() const && = delete;

    [[nodiscard]] Result<TextView, TextError> view() const & noexcept {
        return TextView::check(utf8_);
    }
    void view() && = delete;
    void view() const && = delete;

    [[nodiscard]] std::size_t byte_size() const noexcept { return utf8_.size(); }

    [[nodiscard]] bool empty() const noexcept { return utf8_.empty(); }

    [[nodiscard]] std::size_t code_points() const noexcept {
        std::size_t count = 0;
        for (std::size_t i = 0; i < utf8_.size(); ++i) {
            if (!detail::is_utf8_continuation_char(utf8_[i]))
                ++count;
        }
        return count;
    }

    bool operator==(const Text &) const noexcept = default;

    std::strong_ordering operator<=>(const Text &other) const noexcept {
        const std::size_t min_len =
            utf8_.size() < other.utf8_.size() ? utf8_.size() : other.utf8_.size();
        for (std::size_t i = 0; i < min_len; ++i) {
            const auto a = static_cast<unsigned char>(utf8_[i]);
            const auto b = static_cast<unsigned char>(other.utf8_[i]);
            if (a < b)
                return std::strong_ordering::less;
            if (a > b)
                return std::strong_ordering::greater;
        }
        if (utf8_.size() < other.utf8_.size())
            return std::strong_ordering::less;
        if (utf8_.size() > other.utf8_.size())
            return std::strong_ordering::greater;
        return std::strong_ordering::equal;
    }
};

} // namespace cx
