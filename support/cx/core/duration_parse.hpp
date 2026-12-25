#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "result.hpp"
#include "text.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

namespace cx {

enum class DurationParseErrorCode : std::uint8_t {
    empty_input,
    invalid_number,
    invalid_unit,
    missing_unit,
    fractional_nanosecond,
    overflow,
};

class DurationParseError {
    DurationParseErrorCode kind_;
    std::size_t byte_offset_;

  public:
    constexpr DurationParseError(DurationParseErrorCode kind, std::size_t offset) noexcept
        : kind_(kind), byte_offset_(offset) {}

    [[nodiscard]] constexpr DurationParseErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case DurationParseErrorCode::empty_input: return "cx.core.duration.empty_input";
        case DurationParseErrorCode::invalid_number: return "cx.core.duration.invalid_number";
        case DurationParseErrorCode::invalid_unit: return "cx.core.duration.invalid_unit";
        case DurationParseErrorCode::missing_unit: return "cx.core.duration.missing_unit";
        case DurationParseErrorCode::fractional_nanosecond: return "cx.core.duration.fractional_nanosecond";
        case DurationParseErrorCode::overflow: return "cx.core.duration.overflow";
        }
        return "cx.core.duration.unknown";
    }
    [[nodiscard]] constexpr std::string_view operation() const noexcept { return "parse_duration"; }
    constexpr bool operator==(const DurationParseError&) const noexcept = default;
};

namespace detail {
[[nodiscard]] constexpr bool duration_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
[[nodiscard]] constexpr bool duration_digit(char c) noexcept { return c >= '0' && c <= '9'; }
[[nodiscard]] constexpr std::uint64_t duration_gcd(std::uint64_t a, std::uint64_t b) noexcept {
    while (b != 0) { const auto remainder = a % b; a = b; b = remainder; }
    return a;
}
}

// Parses a signed decimal duration into an exact signed nanosecond count. Terms
// may be concatenated or separated by ASCII whitespace (for example, "1h 2.5ms").
[[nodiscard]] inline Result<std::int64_t, DurationParseError>
parse_duration(TextView input) noexcept {
    const std::string_view s = input.utf8();
    std::size_t i = 0;
    while (i < s.size() && detail::duration_space(s[i])) ++i;
    if (i == s.size()) return std::unexpected(DurationParseError(DurationParseErrorCode::empty_input, i));
    bool negative = false;
    if (s[i] == '+' || s[i] == '-') { negative = s[i] == '-'; ++i; }
    const std::size_t number_start = i;
    std::uint64_t total = 0;
    bool any_term = false;
    constexpr std::uint64_t positive_limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    constexpr std::uint64_t negative_limit = positive_limit + 1;
    const std::uint64_t limit = negative ? negative_limit : positive_limit;

    while (i < s.size()) {
        while (i < s.size() && detail::duration_space(s[i])) ++i;
        if (i == s.size()) break;
        const std::size_t term_start = i;
        std::uint64_t whole = 0;
        bool have_digit = false;
        while (i < s.size() && detail::duration_digit(s[i])) {
            have_digit = true;
            const unsigned d = static_cast<unsigned>(s[i] - '0');
            if (whole > (limit - d) / 10)
                return std::unexpected(DurationParseError(DurationParseErrorCode::overflow, i));
            whole = whole * 10 + d;
            ++i;
        }
        std::uint64_t fraction = 0;
        std::size_t fraction_digits = 0;
        if (i < s.size() && s[i] == '.') {
            ++i;
            const std::size_t frac_start = i;
            while (i < s.size() && detail::duration_digit(s[i])) {
                have_digit = true;
                if (fraction_digits < 19) fraction = fraction * 10 + static_cast<unsigned>(s[i] - '0');
                ++fraction_digits; ++i;
            }
            if (i == frac_start)
                return std::unexpected(DurationParseError(DurationParseErrorCode::invalid_number, i));
        }
        if (!have_digit)
            return std::unexpected(DurationParseError(DurationParseErrorCode::invalid_number, term_start));
        // The canonical formatter emits a space before the unit.
        while (i < s.size() && detail::duration_space(s[i])) ++i;
        const std::size_t unit_start = i;
        while (i < s.size() && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) ++i;
        if (unit_start == i)
            return std::unexpected(DurationParseError(DurationParseErrorCode::missing_unit, i));
        const auto unit = s.substr(unit_start, i - unit_start);
        std::uint64_t scale = 0;
        if (unit == "ns") scale = 1;
        else if (unit == "us") scale = 1000;
        else if (unit == "ms") scale = 1000000;
        else if (unit == "s") scale = 1000000000;
        else if (unit == "min") scale = 60000000000ULL;
        else if (unit == "h") scale = 3600000000000ULL;
        else return std::unexpected(DurationParseError(DurationParseErrorCode::invalid_unit, unit_start));
        if (fraction_digits > 0) {
            if (fraction_digits > 19)
                return std::unexpected(DurationParseError(DurationParseErrorCode::fractional_nanosecond, term_start));
            std::uint64_t denominator = 1;
            for (std::size_t n = 0; n < fraction_digits; ++n) denominator *= 10;
            // Reduce the ratio first so an exact fraction is not rejected
            // by an overflowing intermediate product (e.g. .5 with 19 digits).
            const auto common = detail::duration_gcd(scale, denominator);
            const auto divisor = denominator / common;
            if (fraction % divisor != 0)
                return std::unexpected(DurationParseError(DurationParseErrorCode::fractional_nanosecond, term_start));
            const auto part = (fraction / divisor) * (scale / common);
            if (whole > limit / scale || whole * scale > limit - part || total > limit - whole * scale - part)
                return std::unexpected(DurationParseError(DurationParseErrorCode::overflow, term_start));
            total += whole * scale + part;
        } else {
            if (whole > limit / scale || total > limit - whole * scale)
                return std::unexpected(DurationParseError(DurationParseErrorCode::overflow, term_start));
            total += whole * scale;
        }
        any_term = true;
        if (i < s.size() && !detail::duration_space(s[i]) && !detail::duration_digit(s[i]))
            return std::unexpected(DurationParseError(DurationParseErrorCode::invalid_number, i));
    }
    if (!any_term) return std::unexpected(DurationParseError(DurationParseErrorCode::invalid_number, number_start));
    if (negative) {
        if (total == negative_limit) return std::numeric_limits<std::int64_t>::min();
        return -static_cast<std::int64_t>(total);
    }
    return static_cast<std::int64_t>(total);
}

// Canonical output uses the largest exact unit among h, min, s, ms, us, ns.
// Writes a prefix and reports both written and required byte counts.
[[nodiscard]] constexpr Error::FormatResult
format_duration_into(std::int64_t nanoseconds, std::span<char> buffer) noexcept {
    char text[32]{};
    char* out = text;
    const auto magnitude = nanoseconds < 0
        ? static_cast<std::uint64_t>(-(nanoseconds + 1)) + 1
        : static_cast<std::uint64_t>(nanoseconds);
    if (nanoseconds < 0) *out++ = '-';
    constexpr std::array<std::pair<std::uint64_t, std::string_view>, 6> units{{
        {3600000000000ULL, "h"}, {60000000000ULL, "min"}, {1000000000ULL, "s"},
        {1000000ULL, "ms"}, {1000ULL, "us"}, {1ULL, "ns"}}};
    std::uint64_t divisor = 1;
    std::string_view suffix = "ns";
    for (const auto& u : units) if (magnitude != 0 && magnitude % u.first == 0) { divisor = u.first; suffix = u.second; break; }
    auto converted = std::to_chars(out, text + sizeof(text), magnitude / divisor);
    out = converted.ptr;
    *out++ = ' ';
    for (char c : suffix) *out++ = c;
    Error::FormatResult result{};
    result.required = static_cast<std::size_t>(out - text);
    for (std::size_t n = 0; n < result.required; ++n) {
        if (n < buffer.size()) { buffer[n] = text[n]; ++result.written; }
    }
    return result;
}

[[nodiscard]] constexpr std::string_view duration_parse_error_code(DurationParseErrorCode code) noexcept {
    return DurationParseError(code, 0).code();
}

} // namespace cx
