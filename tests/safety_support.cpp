#include <cx/safety.hpp>
#include <array>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

template <cx::integer T> constexpr bool edges() {
    constexpr auto lo = std::numeric_limits<T>::min();
    constexpr auto hi = std::numeric_limits<T>::max();
    return cx::add_overflows(hi, T{1}) && !cx::add_overflows(lo, T{1}) &&
           cx::wrapping_add(hi, T{1}) == lo && cx::saturating_add(hi, T{1}) == hi &&
           cx::checked_sub(T{1}, T{1}) == T{0} && cx::checked_add(lo, hi) == T(lo + hi) &&
           cx::checked_mul(lo, T{1}) == lo && cx::checked_mul(hi, T{1}) == hi &&
           cx::checked_div(lo, T{1}) == lo && cx::checked_mod(hi, T{1}) == T{0} &&
           cx::checked_shl(T{1}, 2) == T{4};
}
static_assert(edges<std::uint8_t>() && edges<std::int8_t>());
static_assert(edges<std::uint16_t>() && edges<std::int16_t>());
static_assert(edges<std::uint32_t>() && edges<std::int32_t>());
static_assert(edges<std::uint64_t>() && edges<std::int64_t>());
static_assert(cx::saturating_cast<unsigned>(-6) == 0u);
static_assert(cx::saturating_cast<std::int8_t>(255u) == 127);
static_assert(cx::truncating_cast<std::uint8_t>(256) == 0);
static_assert(cx::checked_cast<unsigned>(17) == 17);
static_assert(!std::constructible_from<cx::optional_ref<const int>, int &&>);
static_assert(!std::constructible_from<cx::span<const int>, std::vector<int> &&>);

int main(int argc, char **argv) {
    int a[] = {1, 2, 3};
    cx::span s(a);
    cx::optional_ref ref(a[1]);
    if (argc > 1) {
        std::string_view op(argv[1]);
        int hi = std::numeric_limits<int>::max(), lo = std::numeric_limits<int>::min();
        if (op == "add")
            return cx::checked_add(hi, 1);
        if (op == "sub")
            return cx::checked_sub(lo, 1);
        if (op == "mul")
            return cx::checked_mul(-1, lo);
        if (op == "div")
            return cx::checked_div(lo, -1);
        if (op == "mod")
            return cx::checked_mod(hi, 0);
        if (op == "shift")
            return cx::checked_shl(1, -1);
        if (op == "cast")
            return cx::checked_cast<int>(std::numeric_limits<unsigned>::max());
        if (op == "empty") {
            ref.reset();
            return *ref;
        }
        if (op == "index")
            return s[3];
        if (op == "extent") {
            std::vector<int> v{1};
            return cx::span<int, 2>(v)[0];
        }
        return 23;
    }
    *ref = 5;
    if (s.size() != 3 || s.front() != 1 || s[1] != 5 || s.back() != 3)
        return 1;
    for (int x = -128; x <= 127; ++x)
        for (int y = -128; y <= 127; ++y) {
            auto i = static_cast<std::int8_t>(x), j = static_cast<std::int8_t>(y);
            int sum = x + y;
            bool overflow = sum < -128 || sum > 127;
            if (cx::add_overflows(i, j) != overflow ||
                cx::saturating_add(i, j) != (sum > 127    ? 127
                                             : sum < -128 ? -128
                                                          : sum) ||
                cx::wrapping_add(i, j) != static_cast<std::int8_t>(sum))
                return 2;
            if (!overflow && cx::checked_add(i, j) != sum)
                return 3;
            if (x * y >= -128 && x * y <= 127 && cx::checked_mul(i, j) != x * y)
                return 4;
            if (x - y >= -128 && x - y <= 127 && cx::checked_sub(i, j) != x - y)
                return 5;
        }
    return 0;
}
