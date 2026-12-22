#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "bounded.hpp"
#include "result.hpp"

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx {

// Borrowed byte views: explicit byte length, embedded NUL allowed.
using Bytes = std::span<const std::byte>;
using MutableBytes = std::span<std::byte>;

enum class TextErrorCode : std::uint8_t {
    invalid_utf8,
    out_of_range,
    invalid_boundary,
};

enum class TextOperation : std::uint8_t {
    none,
    text_check,
    text_slice_bytes,
};

// Fixed-size owning error value for UTF-8 text validation and byte slicing.
// Preserves cx::Error's existing ABI while carrying an exact byte offset.
// Never allocates and never stores or echoes caller text, pointers, tokens,
// or arbitrary context strings.
class TextError {
    std::size_t byte_offset_;
    TextErrorCode kind_;
    TextOperation operation_;

  public:
    TextError() = delete;

    constexpr explicit TextError(TextErrorCode kind, std::size_t byte_offset,
                                 TextOperation operation = TextOperation::none) noexcept
        : byte_offset_(byte_offset), kind_(kind), operation_(operation) {}

    [[nodiscard]] static constexpr TextError
    invalid_utf8(std::size_t byte_offset,
                 TextOperation operation = TextOperation::none) noexcept {
        return TextError(TextErrorCode::invalid_utf8, byte_offset, operation);
    }

    [[nodiscard]] static constexpr TextError
    out_of_range(std::size_t byte_offset,
                 TextOperation operation = TextOperation::none) noexcept {
        return TextError(TextErrorCode::out_of_range, byte_offset, operation);
    }

    [[nodiscard]] static constexpr TextError
    invalid_boundary(std::size_t byte_offset,
                     TextOperation operation = TextOperation::none) noexcept {
        return TextError(TextErrorCode::invalid_boundary, byte_offset, operation);
    }

    [[nodiscard]] constexpr TextErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr TextOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case TextErrorCode::invalid_utf8:
            return "cx.text.invalid_utf8";
        case TextErrorCode::out_of_range:
            return "cx.text.out_of_range";
        case TextErrorCode::invalid_boundary:
            return "cx.text.invalid_boundary";
        }
        return "cx.text.unknown";
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.text"; }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case TextOperation::none:
            return "";
        case TextOperation::text_check:
            return "TextView::check";
        case TextOperation::text_slice_bytes:
            return "TextView::slice_bytes";
        }
        return "";
    }

    constexpr bool operator==(const TextError &) const noexcept = default;
};

namespace detail {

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

} // namespace detail

// Checked borrowed UTF-8 text view.
// Invariant: utf8_ contains valid Unicode scalar UTF-8 as long as the caller
// keeps the backing storage alive and unmodified.
class TextView {
    std::string_view utf8_;

    constexpr explicit TextView(std::string_view utf8) noexcept : utf8_(utf8) {}

  public:
    constexpr TextView() noexcept = default;
    constexpr TextView(const TextView &) noexcept = default;
    constexpr TextView(TextView &&) noexcept = default;
    constexpr TextView &operator=(const TextView &) noexcept = default;
    constexpr TextView &operator=(TextView &&) noexcept = default;
    constexpr ~TextView() noexcept = default;

    [[nodiscard]] static constexpr Result<TextView, TextError>
    check(std::string_view input) noexcept {
        const std::size_t invalid_at = detail::find_first_invalid_utf8(input);
        if (invalid_at != input.size())
            return std::unexpected(
                TextError::invalid_utf8(invalid_at, TextOperation::text_check));
        return TextView(input);
    }

    // Preserve array bounds and interior NUL. Strip only one final terminator.
    template <std::size_t N>
        requires(N > 0)
    [[nodiscard]] static constexpr Result<TextView, TextError>
    check(const char (&input)[N]) noexcept {
        const std::size_t size = input[N - 1] == '\0' ? N - 1 : N;
        return check(std::string_view(input, size));
    }

    // A view cannot outlive a temporary array owner. Literals are lvalue arrays.
    template <std::size_t N> static void check(char (&&)[N]) = delete;
    template <std::size_t N> static void check(const char (&&)[N]) = delete;

    static void check(std::nullptr_t) = delete;

    // Reject temporary non-borrowed owning string-like values (including
    // std::string&& and const std::string&&). Explicitly erased string_view
    // values remain subject to the caller's lifetime and immutability contract.
    template <class T>
        requires(!std::is_lvalue_reference_v<T> &&
                 !std::is_pointer_v<std::remove_cvref_t<T>> &&
                 !std::ranges::borrowed_range<T> &&
                 std::convertible_to<T, std::string_view>)
    static void check(T &&) = delete;

    [[nodiscard]] constexpr std::string_view utf8() const noexcept { return utf8_; }

    [[nodiscard]] constexpr std::size_t byte_size() const noexcept { return utf8_.size(); }

    [[nodiscard]] constexpr bool empty() const noexcept { return utf8_.empty(); }

    [[nodiscard]] constexpr std::size_t code_points() const noexcept {
        std::size_t count = 0;
        for (std::size_t i = 0; i < utf8_.size(); ++i) {
            if (!detail::is_utf8_continuation_char(utf8_[i]))
                ++count;
        }
        return count;
    }

    // Checked byte slicing: verifies 0 <= offset <= byte_size() and
    // 0 <= count <= byte_size() - offset without addition overflow, and
    // requires both offset and offset + count to lie on UTF-8 code-point
    // boundaries. Allows empty slices at any valid boundary including
    // (byte_size(), 0).
    template <class... Explicit, detail::index_value Offset, detail::index_value Count>
        requires(sizeof...(Explicit) == 0)
    [[nodiscard]] constexpr Result<TextView, TextError>
    slice_bytes(Offset offset, Count count) const noexcept {
        const std::size_t size = utf8_.size();
        const auto raw_off = detail::unwrap_index(offset);
        const auto raw_cnt = detail::unwrap_index(count);
        if (std::cmp_less(raw_off, 0))
            return std::unexpected(
                TextError::out_of_range(0, TextOperation::text_slice_bytes));
        if (std::cmp_greater(raw_off, size))
            return std::unexpected(
                TextError::out_of_range(size, TextOperation::text_slice_bytes));
        const std::size_t off = static_cast<std::size_t>(raw_off);
        if (std::cmp_less(raw_cnt, 0))
            return std::unexpected(
                TextError::out_of_range(off, TextOperation::text_slice_bytes));
        const std::size_t remaining = size - off;
        if (std::cmp_greater(raw_cnt, remaining))
            return std::unexpected(
                TextError::out_of_range(size, TextOperation::text_slice_bytes));
        const std::size_t cnt = static_cast<std::size_t>(raw_cnt);
        const std::size_t end = off + cnt;
        if (off < size && detail::is_utf8_continuation_char(utf8_[off]))
            return std::unexpected(
                TextError::invalid_boundary(off, TextOperation::text_slice_bytes));
        if (end < size && detail::is_utf8_continuation_char(utf8_[end]))
            return std::unexpected(
                TextError::invalid_boundary(end, TextOperation::text_slice_bytes));
        return TextView(utf8_.substr(off, cnt));
    }

    constexpr bool operator==(const TextView &) const noexcept = default;

    constexpr std::strong_ordering operator<=>(const TextView &other) const noexcept {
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
