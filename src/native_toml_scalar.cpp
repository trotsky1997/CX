// SPDX-License-Identifier: Apache-2.0
#include "native_toml_scalar.hpp"
#include <cerrno>
#include <cstdlib>

namespace cx::toml_native {
namespace {
constexpr std::size_t token_limit = 1024;
constexpr std::uint64_t sign_bit = std::uint64_t{1} << 63;
constexpr std::uint64_t inf_bits = std::uint64_t{0x7ff} << 52;
static_assert(sizeof(double) == 8 && __DBL_MANT_DIG__ == 53 && __DBL_MAX_EXP__ == 1024);

ScalarResult result(ScalarStatus status, ScalarKind kind, std::size_t offset) noexcept {
    ScalarResult out;
    out.status = status;
    out.kind = kind;
    out.errorOffset = offset;
    return out;
}
bool decimal(char c) noexcept { return c >= '0' && c <= '9'; }
unsigned digit(char c) noexcept {
    if (decimal(c)) return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c - 'A') + 10;
    return 16;
}
// Validate one nonempty digit sequence; consume no delimiter. On failure,
// at denotes the first invalid underscore, or the missing initial digit.
bool digits(std::string_view s, std::size_t& at, unsigned base) noexcept {
    if (at >= s.size() || digit(s[at]) >= base) return false;
    ++at;
    while (at < s.size()) {
        if (digit(s[at]) < base) { ++at; continue; }
        if (s[at] != '_') break;
        if (at + 1 >= s.size() || digit(s[at + 1]) >= base) return false;
        at += 2;
    }
    return true;
}
ScalarResult integer(std::string_view s, std::size_t at, unsigned base, bool negative) noexcept {
    const auto begin = at;
    if (!digits(s, at, base) || at != s.size())
        return result(ScalarStatus::invalid, ScalarKind::integer, at);
    const auto limit = negative ? sign_bit : sign_bit - 1;
    std::uint64_t value = 0;
    for (std::size_t i = begin; i < at; ++i) {
        if (s[i] == '_') continue;
        const auto d = digit(s[i]);
        if (value > (limit - d) / base)
            return result(ScalarStatus::invalid, ScalarKind::integer, i);
        value = value * base + d;
    }
    auto out = result(ScalarStatus::valid, ScalarKind::integer, at);
    if (!negative) out.integer = static_cast<std::int64_t>(value);
    else if (value == sign_bit) out.integer = -9223372036854775807LL - 1;
    else out.integer = -static_cast<std::int64_t>(value);
    return out;
}

std::uint64_t double_bits(double value) noexcept {
    std::uint64_t bits = 0;
    __builtin_memcpy(&bits, &value, sizeof bits);
    return bits;
}
ScalarResult floating(std::string_view s, std::size_t exponent, bool special) noexcept {
    // C provider requires NUL termination. The token's grammar was checked
    // before conversion, so its broader C syntax cannot accept extra TOML.
    // Four trailing zeros also bound the provider's short prefix lookahead.
    char normalized[token_limit + 4];
    std::size_t size = 0;
    bool nonzero = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '_') continue;
        if (i < exponent && s[i] >= '1' && s[i] <= '9') nonzero = true;
        normalized[size++] = s[i];
    }
    for (unsigned i = 0; i < 4; ++i) normalized[size + i] = 0;
    char* end = nullptr;
    const int prior_errno = errno;
    errno = 0;
    const double value = std::strtod(normalized, &end);
    errno = prior_errno;
    if (end != normalized + size)
        return result(ScalarStatus::unsupported, ScalarKind::floating, s.size());
    const auto magnitude = double_bits(value) & (sign_bit - 1);
    const bool finite = magnitude < inf_bits;
    // The actual C provider sets ERANGE for subnormals too. A nonzero
    // subnormal is representable, so errno by itself is not a refusal.
    // Like finite from_chars range failure, never silently turn overflowing
    // decimal syntax into infinity or underflowing nonzero syntax into zero.
    if ((!special && (!finite || (nonzero && magnitude == 0))) ||
        (special && finite))
        return result(ScalarStatus::unsupported, ScalarKind::floating, s.size());
    auto out = result(ScalarStatus::valid, ScalarKind::floating, s.size());
    out.floating = value;
    out.floatingFinite = finite;
    return out;
}

bool fixed(std::string_view s, std::size_t& at, unsigned count, unsigned& value) noexcept {
    value = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (at >= s.size() || !decimal(s[at])) return false;
        value = value * 10 + digit(s[at++]);
    }
    return true;
}
bool character(std::string_view s, std::size_t& at, char expected) noexcept {
    if (at >= s.size() || s[at] != expected) return false;
    ++at;
    return true;
}
bool date(std::string_view s, std::size_t& at) noexcept {
    unsigned year, month, day;
    if (!fixed(s, at, 4, year) || !character(s, at, '-')) return false;
    const auto monthAt = at;
    if (!fixed(s, at, 2, month)) return false;
    if (!month || month > 12) { at = monthAt; return false; }
    if (!character(s, at, '-')) return false;
    const auto dayAt = at;
    if (!fixed(s, at, 2, day)) return false;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    const unsigned maximum = month == 2 ? (leap ? 29 : 28) :
        month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
    if (!day || day > maximum) { at = dayAt; return false; }
    return true;
}
bool time(std::string_view s, std::size_t& at, bool& leapSecond) noexcept {
    unsigned hour, minute, second;
    const auto hourAt = at;
    if (!fixed(s, at, 2, hour)) return false;
    if (hour > 23) { at = hourAt; return false; }
    if (!character(s, at, ':')) return false;
    const auto minuteAt = at;
    if (!fixed(s, at, 2, minute)) return false;
    if (minute > 59) { at = minuteAt; return false; }
    if (!character(s, at, ':')) return false;
    const auto secondAt = at;
    if (!fixed(s, at, 2, second)) return false;
    if (second > 60) { at = secondAt; return false; }
    // RFC3339 leap seconds need calendar/time-zone data not owned here.
    // Old vendor disallowed second60 too; report unsupported, not valid.
    leapSecond = second == 60;
    if (at < s.size() && s[at] == '.') {
        ++at;
        if (at >= s.size() || !decimal(s[at])) return false;
        while (at < s.size() && decimal(s[at])) ++at;
    }
    return true;
}
ScalarResult temporal(std::string_view s, bool hasDate) noexcept {
    std::size_t at = 0;
    auto kind = hasDate ? ScalarKind::local_date : ScalarKind::local_time;
    if (hasDate) {
        if (!date(s, at)) return result(ScalarStatus::invalid, kind, at);
        if (at == s.size()) return result(ScalarStatus::valid, kind, at);
        if (s[at] != 'T' && s[at] != 't' && s[at] != ' ')
            return result(ScalarStatus::invalid, kind, at);
        ++at;
        kind = ScalarKind::local_date_time;
    }
    bool leapSecond = false;
    const auto timeAt = at;
    if (!time(s, at, leapSecond)) return result(ScalarStatus::invalid, kind, at);
    if (hasDate && at < s.size()) {
        kind = ScalarKind::offset_date_time;
        const auto zone = s[at++];
        if (zone != 'Z' && zone != 'z') {
            if (zone != '+' && zone != '-')
                return result(ScalarStatus::invalid, kind, at - 1);
            unsigned hour, minute;
            const auto hourAt = at;
            if (!fixed(s, at, 2, hour)) return result(ScalarStatus::invalid, kind, at);
            if (hour > 23) return result(ScalarStatus::invalid, kind, hourAt);
            if (!character(s, at, ':')) return result(ScalarStatus::invalid, kind, at);
            const auto minuteAt = at;
            if (!fixed(s, at, 2, minute)) return result(ScalarStatus::invalid, kind, at);
            if (minute > 59) return result(ScalarStatus::invalid, kind, minuteAt);
        }
    }
    if (at != s.size()) return result(ScalarStatus::invalid, kind, at);
    if (leapSecond) return result(ScalarStatus::unsupported, kind, timeAt + 6);
    // Date/time fractions remain as exact counted source spelling. No UTC
    // conversion, numeric fractional rounding, or leap second proof here.
    return result(ScalarStatus::valid, kind, at);
}
}

ScalarResult parse_scalar(std::string_view s) noexcept {
    if (s.empty()) return result(ScalarStatus::invalid, ScalarKind::integer, 0);
    if (s.size() > token_limit)
        return result(ScalarStatus::unsupported, ScalarKind::integer, token_limit);
    if (s == "true" || s == "false") {
        auto out = result(ScalarStatus::valid, ScalarKind::boolean, s.size());
        out.boolean = s[0] == 't';
        return out;
    }
    if (s.size() > 4 && decimal(s[0]) && s[4] == '-')
        return temporal(s, true);
    if (s.size() > 2 && decimal(s[0]) && s[2] == ':')
        return temporal(s, false);
    std::size_t at = 0;
    const bool negative = s[0] == '-';
    const bool sign = negative || s[0] == '+';
    if (sign) ++at;
    if (at == s.size()) return result(ScalarStatus::invalid, ScalarKind::integer, at);
    if (s.substr(at) == "inf" || s.substr(at) == "nan")
        return floating(s, s.size(), true);
    if (!sign && s.size() >= 2 && s[0] == '0') {
        unsigned base = 0;
        if (s[1] == 'x') base = 16;
        if (s[1] == 'o') base = 8;
        if (s[1] == 'b') base = 2;
        if (base) return integer(s, 2, base, false);
    }
    const auto begin = at;
    if (!digits(s, at, 10)) return result(ScalarStatus::invalid, ScalarKind::integer, at);
    if (s[begin] == '0' && at != begin + 1)
        return result(ScalarStatus::invalid, ScalarKind::integer, begin + 1);
    if (at == s.size()) return integer(s, begin, 10, negative);
    bool hasFraction = false, hasExponent = false;
    if (s[at] == '.') {
        hasFraction = true;
        ++at;
        if (!digits(s, at, 10)) return result(ScalarStatus::invalid, ScalarKind::floating, at);
    }
    const auto exponent = at;
    if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
        hasExponent = true;
        ++at;
        if (at < s.size() && (s[at] == '+' || s[at] == '-')) ++at;
        if (!digits(s, at, 10)) return result(ScalarStatus::invalid, ScalarKind::floating, at);
    }
    if (at != s.size() || (!hasFraction && !hasExponent))
        return result(ScalarStatus::invalid, ScalarKind::floating, at);
    return floating(s, exponent, false);
}
}
