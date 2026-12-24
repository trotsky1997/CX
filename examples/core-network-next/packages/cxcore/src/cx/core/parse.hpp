#pragma once
// SPDX-License-Identifier: Apache-2.0

#if !defined(CX_CORE_BUILDING_MODULE)
#include "text.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>
#endif

namespace cx {

enum class ParseErrorCode : std::uint8_t {
    invalid_options,
    empty_input,
    sign_only,
    invalid_sign,
    invalid_digit,
    overflow,
};

class ParseError {
    ParseErrorCode kind_;
    std::size_t byte_offset_;

  public:
    constexpr ParseError(ParseErrorCode kind, std::size_t offset) noexcept
        : kind_(kind), byte_offset_(offset) {}
    [[nodiscard]] constexpr ParseErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case ParseErrorCode::invalid_options: return "cx.core.parse.invalid_options";
        case ParseErrorCode::empty_input: return "cx.core.parse.empty_input";
        case ParseErrorCode::sign_only: return "cx.core.parse.sign_only";
        case ParseErrorCode::invalid_sign: return "cx.core.parse.invalid_sign";
        case ParseErrorCode::invalid_digit: return "cx.core.parse.invalid_digit";
        case ParseErrorCode::overflow: return "cx.core.parse.overflow";
        }
        return "cx.core.parse.unknown";
    }
    [[nodiscard]] constexpr std::string_view operation() const noexcept { return "parse_integer"; }
    constexpr bool operator==(const ParseError&) const noexcept = default;
};

enum class ParseWhitespace : std::uint8_t { reject, trim_ascii };

struct ParseIntegerOptions {
    int base{10};
    ParseWhitespace whitespace{ParseWhitespace::reject};
    bool allow_leading_plus{false};
};

[[nodiscard]] constexpr bool detail_parse_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

template <integer T>
[[nodiscard]] inline Result<T, ParseError>
parse_integer(TextView input, ParseIntegerOptions options = {}) noexcept {
    const std::string_view original = input.utf8();
    if (options.base < 2 || options.base > 36 ||
        (options.whitespace != ParseWhitespace::reject &&
         options.whitespace != ParseWhitespace::trim_ascii))
        return std::unexpected(ParseError(ParseErrorCode::invalid_options, 0));

    std::size_t first = 0, last = original.size();
    if (options.whitespace == ParseWhitespace::trim_ascii) {
        while (first < last && detail_parse_ascii_space(original[first])) ++first;
        while (last > first && detail_parse_ascii_space(original[last - 1])) --last;
    } else {
        for (std::size_t i = 0; i < original.size(); ++i)
            if (detail_parse_ascii_space(original[i]))
                return std::unexpected(ParseError(ParseErrorCode::invalid_digit, i));
    }
    if (first == last)
        return std::unexpected(ParseError(ParseErrorCode::empty_input, first));

    std::size_t digits = first;
    if (original[digits] == '+' || original[digits] == '-') {
        const char sign = original[digits];
        if (sign == '+' && !options.allow_leading_plus)
            return std::unexpected(ParseError(ParseErrorCode::invalid_sign, digits));
        if (sign == '-' && !std::is_signed_v<T>)
            return std::unexpected(ParseError(ParseErrorCode::invalid_sign, digits));
        ++digits;
        if (digits == last)
            return std::unexpected(ParseError(ParseErrorCode::sign_only, digits));
    }

    T value{};
    const char* begin = original.data() + first;
    const char* end = original.data() + last;
    auto parsed = std::from_chars(begin, end, value, options.base);
    if (parsed.ec == std::errc::result_out_of_range)
        return std::unexpected(ParseError(ParseErrorCode::overflow,
                                          static_cast<std::size_t>(parsed.ptr - original.data())));
    if (parsed.ec == std::errc::invalid_argument)
        return std::unexpected(ParseError(ParseErrorCode::invalid_digit, digits));
    if (parsed.ptr != end)
        return std::unexpected(ParseError(ParseErrorCode::invalid_digit,
                                          static_cast<std::size_t>(parsed.ptr - original.data())));
    return value;
}

} // namespace cx
