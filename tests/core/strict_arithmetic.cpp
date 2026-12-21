// SPDX-License-Identifier: Apache-2.0
// Run on both the host compiler and hosted CXC. The signed int oracle
// covers the full Cartesian product of either eight-bit domain.
#include <cx/core/bounded.hpp>
#include <climits>
#include <cstdio>
#include <string_view>
#include <cstdint>
#include <limits>
#include <utility>

namespace c = cx::core;
static_assert(CHAR_BIT == 8 && INT_MAX >= 65535);

template<c::Integer T>
bool agrees(c::Result<T> result, int expected, std::FILE* table) {
    if (table) {
        const unsigned char row[] = {static_cast<unsigned char>(result.has_value()),
                                     static_cast<unsigned char>(result.value_or(0))};
        if (std::fwrite(row, 1, sizeof(row), table) != sizeof(row)) return false;
    }
    if (std::in_range<T>(expected))
        return result && *result == expected;
    return !result && result.error().kind == c::Errc::overflow;
}

template<c::Integer T>
bool check_domain(std::FILE* table) {
    using Port = cx::Bounded<std::uint8_t, 1, 99>;
    using Signed = cx::Bounded<std::int8_t, -10, 10>;
    constexpr int lo = std::numeric_limits<T>::min();
    constexpr int hi = std::numeric_limits<T>::max();
    for (int a = lo; a <= hi; ++a) {
        const auto x = static_cast<T>(a);
        const auto p = Port::make(x);
        const auto s = Signed::make(x);
        if ((p.has_value() != (1 <= a && a <= 99)) || (p && p->value() != a)) return false;
        if ((s.has_value() != (-10 <= a && a <= 10)) || (s && s->value() != a)) return false;
        for (int b = lo; b <= hi; ++b) {
            const auto y = static_cast<T>(b);
            if (!agrees(c::try_add(x, y), a+b, table) ||
                !agrees(c::try_sub(x, y), a-b, table) ||
                !agrees(c::try_mul(x, y), a*b, table)) return false;
        }
    }
    return true;
}

template<c::Integer T>
constexpr bool extremes() {
    constexpr T lo = std::numeric_limits<T>::min();
    constexpr T hi = std::numeric_limits<T>::max();
    if (c::try_add(hi, T{1}) || c::try_sub(lo, T{1}) || c::try_mul(hi, T{2})) return false;
    if (c::try_mul(T{0}, lo) != T{0} || c::try_add(hi, T{0}) != hi) return false;
    if constexpr (std::is_signed_v<T>) {
        if (c::try_mul(lo, T{-1}) || c::try_mul(T{-1}, lo)) return false;
        if (c::try_mul(lo, T{1}) != lo || c::try_sub(lo, lo) != T{0}) return false;
        if (c::try_mul(T{-1}, hi) != -hi || c::try_mul(hi, T{-1}) != -hi) return false;
    }
    return true;
}
static_assert(extremes<std::int16_t>() && extremes<std::uint16_t>());
static_assert(extremes<std::int32_t>() && extremes<std::uint32_t>());
static_assert(extremes<std::int64_t>() && extremes<std::uint64_t>());

int main(int argc, char** argv) {
    bool emit = argc == 2 && std::string_view(argv[1]) == "--table";
    auto table = emit ? std::fopen("arithmetic.bin", "wb") : nullptr;
    if (emit && !table) return 2;
    bool ok = check_domain<std::uint8_t>(table) && check_domain<std::int8_t>(table);
    if (table && std::fclose(table)) return 3;
    return ok ? 0 : 1;
}
