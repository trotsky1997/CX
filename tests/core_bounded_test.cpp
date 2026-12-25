// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

// --- Compile-time trait, constraint, constexpr, and noexcept checks ---

enum UnscopedEnum { ue_zero = 0, ue_one = 1 };
enum class ScopedEnum : int { zero = 0, one = 1 };
struct ImplicitInt {
    constexpr operator int() const noexcept { return 1; }
};

using SmallIndex = cx::Bounded<int, 0, 99>;
using NonZeroRange = cx::Bounded<int, 1, 10>;
using SignedNegRange = cx::Bounded<int, -5, 5>;
using U8Range = cx::Bounded<std::uint8_t, 10, 200>;

// Value-type, no invalid default state, immutability-by-interface, zero size overhead.
static_assert(!std::default_initializable<SmallIndex>);
static_assert(!std::default_initializable<NonZeroRange>);
static_assert(!std::default_initializable<cx::Error>);
static_assert(std::is_trivially_copyable_v<SmallIndex>);
static_assert(std::is_trivially_copyable_v<cx::Error>);
static_assert(sizeof(SmallIndex) == sizeof(int));
static_assert(sizeof(U8Range) == sizeof(std::uint8_t));
static_assert(sizeof(cx::Bounded<std::int64_t, -100, 100>) == sizeof(std::int64_t));
static_assert(!std::convertible_to<SmallIndex, int>);
static_assert(!std::constructible_from<SmallIndex, int>);
static_assert(std::same_as<decltype(std::declval<SmallIndex &>().value()), int>);
static_assert(std::same_as<decltype(std::declval<const SmallIndex &>().value()), int>);
static_assert(std::same_as<decltype(std::declval<cx::Result<int>&>().value()), int&>);
static_assert(noexcept(cx::ok()));
static_assert(noexcept(SmallIndex::make(0)));
static_assert(noexcept(std::declval<SmallIndex>().value()));
static_assert(noexcept(cx::try_cast<unsigned>(0)));
static_assert(noexcept(cx::try_add(1, 2)));
static_assert(noexcept(cx::try_sub(1, 2)));
static_assert(noexcept(cx::try_mul(1, 2)));
static_assert(noexcept(cx::try_div(1, 2)));
static_assert(noexcept(cx::try_mod(1, 2)));
static_assert(noexcept(cx::try_shl(1, 2)));
static_assert(noexcept(cx::try_at(std::declval<std::vector<int> &>(), 0)));
static_assert(noexcept(cx::try_at(std::declval<std::array<int, 4> &>(), 0)));
static_assert(noexcept(cx::try_at(std::declval<std::span<int>>(), 0)));
static_assert(noexcept(cx::try_at(std::declval<std::deque<int> &>(), 0)));
static_assert(noexcept(cx::slice(std::declval<std::vector<int> &>(), 0, 0)));

// Owning Error IDs reject temporary strings, string_view, and raw C strings.
static_assert(!std::constructible_from<cx::Error, cx::ErrorCode, std::string_view>);
static_assert(!std::constructible_from<cx::Error, cx::ErrorCode, std::string>);
static_assert(!std::constructible_from<cx::Error, cx::ErrorCode, const char *>);
static_assert(!std::constructible_from<cx::Error, std::string_view>);
static_assert(!std::constructible_from<cx::Error, std::string>);

template <class Arg>
concept can_error_out_of_range =
    requires(Arg &&a) { cx::Error::out_of_range(std::forward<Arg>(a)); };
template <class Arg>
concept can_error_overflow = requires(Arg &&a) { cx::Error::overflow(std::forward<Arg>(a)); };

static_assert(can_error_out_of_range<cx::CoreOperation>);
static_assert(!can_error_out_of_range<std::string>);
static_assert(!can_error_out_of_range<std::string_view>);
static_assert(!can_error_out_of_range<const char *>);
static_assert(!can_error_overflow<std::string>);
static_assert(!can_error_overflow<std::string_view>);

// Explicit template input-parameter overrides are rejected to prevent pre-validation narrowing.
template <class B, class ExplicitArg, class Arg>
concept can_make_explicit = requires(Arg x) { B::template make<ExplicitArg>(x); };

static_assert(!can_make_explicit<cx::Bounded<std::uint8_t, 0, 10>, std::uint8_t, int>);
static_assert(!can_make_explicit<SmallIndex, int, double>);
static_assert(!can_make_explicit<SmallIndex, int, int>);

template <class To, class ExplicitInput, class Arg>
concept can_try_cast_explicit_input = requires(Arg x) { cx::try_cast<To, ExplicitInput>(x); };

static_assert(!can_try_cast_explicit_input<std::uint8_t, std::uint8_t, int>);
static_assert(!can_try_cast_explicit_input<int, int, double>);

template <class ExplicitArg, class A, class B>
concept can_try_add_explicit = requires(A a, B b) { cx::try_add<ExplicitArg>(a, b); };
template <class ExplicitArg, class A, class B>
concept can_try_sub_explicit = requires(A a, B b) { cx::try_sub<ExplicitArg>(a, b); };
template <class ExplicitArg, class A, class B>
concept can_try_mul_explicit = requires(A a, B b) { cx::try_mul<ExplicitArg>(a, b); };
template <class ExplicitArg, class A, class B>
concept can_try_div_explicit = requires(A a, B b) { cx::try_div<ExplicitArg>(a, b); };
template <class ExplicitArg, class A, class B>
concept can_try_mod_explicit = requires(A a, B b) { cx::try_mod<ExplicitArg>(a, b); };
template <class ExplicitT, class ExplicitU, class A, class B>
concept can_try_shl_explicit = requires(A a, B b) { cx::try_shl<ExplicitT, ExplicitU>(a, b); };

static_assert(!can_try_add_explicit<std::uint8_t, int, std::uint8_t>);
static_assert(!can_try_add_explicit<int, int, int>);
static_assert(!can_try_sub_explicit<std::uint8_t, int, std::uint8_t>);
static_assert(!can_try_mul_explicit<std::uint8_t, int, std::uint8_t>);
static_assert(!can_try_div_explicit<std::uint8_t, int, std::uint8_t>);
static_assert(!can_try_mod_explicit<std::uint8_t, int, std::uint8_t>);
static_assert(!can_try_shl_explicit<std::uint8_t, std::uint8_t, int, int>);

template <class ExplicitRange, class ExplicitIdx, class Range, class Idx>
concept can_try_at_explicit = requires(Range &&r, Idx i) {
    cx::try_at<ExplicitRange, ExplicitIdx>(std::forward<Range>(r), i);
};
static_assert(!can_try_at_explicit<std::vector<int> &, std::uint8_t, std::vector<int> &, int>);

template <class ExplicitRange, class ExplicitOff, class ExplicitCnt, class Range, class Off,
          class Cnt>
concept can_slice_explicit = requires(Range &&r, Off o, Cnt c) {
    cx::slice<ExplicitRange, ExplicitOff, ExplicitCnt>(std::forward<Range>(r), o, c);
};
static_assert(!can_slice_explicit<std::vector<int> &, std::uint8_t, std::uint8_t,
                                  std::vector<int> &, int, int>);

// Concept checks for rejected factory inputs and arithmetic operand types.
template <class B, class U>
concept can_make = requires(U x) { B::make(x); };

static_assert(can_make<SmallIndex, int>);
static_assert(can_make<SmallIndex, unsigned>);
static_assert(can_make<SmallIndex, std::int64_t>);
static_assert(can_make<SmallIndex, std::uint64_t>);
static_assert(!can_make<SmallIndex, bool>);
static_assert(!can_make<SmallIndex, char>);
static_assert(!can_make<SmallIndex, wchar_t>);
static_assert(!can_make<SmallIndex, char8_t>);
static_assert(!can_make<SmallIndex, char16_t>);
static_assert(!can_make<SmallIndex, char32_t>);
static_assert(!can_make<SmallIndex, double>);
static_assert(!can_make<SmallIndex, UnscopedEnum>);
static_assert(!can_make<SmallIndex, ScopedEnum>);
static_assert(!can_make<SmallIndex, ImplicitInt>);
static_assert(!can_make<SmallIndex, SmallIndex>);

template <class T, class U>
concept can_try_cast = requires(U x) { cx::try_cast<T>(x); };

static_assert(can_try_cast<int, unsigned>);
static_assert(can_try_cast<std::uint8_t, std::int64_t>);
static_assert(!can_try_cast<int, bool>);
static_assert(!can_try_cast<bool, int>);
static_assert(!can_try_cast<int, char>);
static_assert(!can_try_cast<char, int>);
static_assert(!can_try_cast<int, double>);
static_assert(!can_try_cast<int, ScopedEnum>);
static_assert(!can_try_cast<int, ImplicitInt>);
static_assert(!can_try_cast<const int, int>);

template <class A, class B>
concept can_try_add = requires(A a, B b) { cx::try_add(a, b); };
template <class A, class B>
concept can_try_sub = requires(A a, B b) { cx::try_sub(a, b); };
template <class A, class B>
concept can_try_mul = requires(A a, B b) { cx::try_mul(a, b); };
template <class A, class B>
concept can_try_div = requires(A a, B b) { cx::try_div(a, b); };
template <class A, class B>
concept can_try_mod = requires(A a, B b) { cx::try_mod(a, b); };
template <class A, class B>
concept can_try_shl = requires(A a, B b) { cx::try_shl(a, b); };

static_assert(can_try_add<int, int>);
static_assert(!can_try_add<int, unsigned>);
static_assert(!can_try_add<std::int8_t, int>);
static_assert(!can_try_add<int, long long>);
static_assert(!can_try_add<bool, bool>);
static_assert(!can_try_add<char, char>);
static_assert(!can_try_add<double, double>);
static_assert(!can_try_add<ScopedEnum, ScopedEnum>);
static_assert(!can_try_add<SmallIndex, SmallIndex>);

static_assert(!can_try_sub<int, unsigned>);
static_assert(!can_try_mul<std::uint16_t, std::uint32_t>);
static_assert(!can_try_div<int, std::int64_t>);
static_assert(!can_try_mod<unsigned, std::uint64_t>);

static_assert(can_try_shl<std::uint64_t, int>);
static_assert(can_try_shl<std::int32_t, std::uint8_t>);
static_assert(!can_try_shl<bool, int>);
static_assert(!can_try_shl<int, bool>);
static_assert(!can_try_shl<char, int>);
static_assert(!can_try_shl<int, char>);
static_assert(!can_try_shl<double, int>);
static_assert(!can_try_shl<int, double>);

// Static at, dynamic try_at, and slice constraints + const/lifetime checks.
template <class Container, class Index>
concept can_at = requires(Container &&c, Index i) { cx::at(std::forward<Container>(c), i); };

template <class Container, class Index>
concept can_try_at =
    requires(Container &&c, Index i) { cx::try_at(std::forward<Container>(c), i); };

template <class Container, class Off, class Cnt>
concept can_slice = requires(Container &&c, Off o, Cnt n) {
    cx::slice(std::forward<Container>(c), o, n);
};

static_assert(can_at<std::array<int, 100> &, SmallIndex>);
static_assert(can_at<const std::array<int, 100> &, SmallIndex>);
static_assert(!can_at<std::array<int, 99> &, SmallIndex>);
static_assert(!can_at<const std::array<int, 99> &, SmallIndex>);
static_assert(!can_at<std::array<int, 100> &&, SmallIndex>);
static_assert(!can_at<const std::array<int, 100> &&, SmallIndex>);
static_assert(!can_at<std::array<int, 10> &, SignedNegRange>);
static_assert(!can_at<std::array<int, 100> &, int>);

static_assert(can_at<int (&)[100], SmallIndex>);
static_assert(can_at<const int (&)[100], SmallIndex>);
static_assert(!can_at<int (&)[99], SmallIndex>);
static_assert(!can_at<int (&&)[100], SmallIndex>);

static_assert(can_at<std::span<int, 100>, SmallIndex>);
static_assert(can_at<std::span<const int, 100>, SmallIndex>);
static_assert(!can_at<std::span<int, 99>, SmallIndex>);
static_assert(!can_at<std::span<int>, SmallIndex>);

static_assert(can_at<cx::span<int, 100>, SmallIndex>);
static_assert(can_at<cx::span<const int, 100>, SmallIndex>);
static_assert(!can_at<cx::span<int, 99>, SmallIndex>);
static_assert(!can_at<cx::span<int>, SmallIndex>);

static_assert(std::same_as<decltype(cx::at(std::declval<std::array<int, 100> &>(),
                                           std::declval<SmallIndex>())),
                           int &>);
static_assert(std::same_as<decltype(cx::at(std::declval<const std::array<int, 100> &>(),
                                           std::declval<SmallIndex>())),
                           const int &>);
static_assert(
    std::same_as<decltype(cx::at(std::declval<int (&)[100]>(), std::declval<SmallIndex>())),
                 int &>);
static_assert(
    std::same_as<decltype(cx::at(std::declval<const int (&)[100]>(), std::declval<SmallIndex>())),
                 const int &>);
static_assert(std::same_as<decltype(cx::at(std::declval<std::span<const int, 100>>(),
                                           std::declval<SmallIndex>())),
                           const int &>);

static_assert(can_try_at<std::vector<int> &, int>);
static_assert(can_try_at<const std::vector<int> &, SmallIndex>);
static_assert(can_try_at<std::span<const int>, int>);
static_assert(can_try_at<cx::span<int>, int>);
static_assert(can_try_at<std::deque<int> &, int>);
static_assert(!can_try_at<std::vector<int> &&, int>);
static_assert(!can_try_at<std::array<int, 4> &&, int>);
static_assert(!can_try_at<int (&&)[4], int>);
static_assert(!can_try_at<std::vector<bool> &, int>);
static_assert(!can_try_at<const std::vector<bool> &, int>);
static_assert(!can_try_at<std::vector<int> &, bool>);
static_assert(!can_try_at<std::vector<int> &, char>);
static_assert(!can_try_at<std::vector<int> &, double>);

static_assert(
    std::same_as<decltype(cx::try_at(std::declval<std::vector<int> &>(), 0)),
                 cx::Result<std::reference_wrapper<int>>>);
static_assert(
    std::same_as<decltype(cx::try_at(std::declval<const std::vector<int> &>(), 0)),
                 cx::Result<std::reference_wrapper<const int>>>);

static_assert(can_slice<std::vector<int> &, int, int>);
static_assert(can_slice<const std::vector<int> &, SmallIndex, int>);
static_assert(can_slice<std::span<const int>, int, unsigned>);
static_assert(can_slice<cx::span<int>, int, int>);
static_assert(!can_slice<std::vector<int> &&, int, int>);
static_assert(!can_slice<std::array<int, 4> &&, int, int>);
static_assert(!can_slice<int (&&)[4], int, int>);
static_assert(!can_slice<std::vector<bool> &, int, int>);
static_assert(!can_slice<std::deque<int> &, int, int>);
static_assert(!can_slice<std::vector<int> &, bool, int>);
static_assert(!can_slice<std::vector<int> &, int, char>);

static_assert(std::same_as<decltype(cx::slice(std::declval<std::vector<int> &>(), 0, 0)),
                           cx::Result<std::span<int>>>);
static_assert(std::same_as<decltype(cx::slice(std::declval<const std::vector<int> &>(), 0, 0)),
                           cx::Result<std::span<const int>>>);

// Constexpr end-to-end verification.
constexpr bool test_constexpr_all() {
    if (!cx::ok().has_value())
        return false;

    // Bounded::make: cross-signedness, boundaries, copy/assign/compare.
    using Slot = cx::Bounded<unsigned, 0u, 99u>;
    auto bad_neg = Slot::make(-1);
    if (bad_neg || bad_neg.error().code() != "cx.core.out_of_range" ||
        bad_neg.error().kind() != cx::ErrorCode::out_of_range)
        return false;
    auto bad_hi = Slot::make(100);
    if (bad_hi || bad_hi.error().code() != "cx.core.out_of_range")
        return false;
    auto ok0 = Slot::make(0);
    auto ok99 = Slot::make(std::int64_t{99});
    if (!ok0 || !ok99 || ok0->value() != 0u || ok99->value() != 99u)
        return false;
    Slot copied = *ok0;
    copied = *ok99;
    if (copied != *ok99 || !(*ok0 < copied))
        return false;

    // Singleton bounded interval.
    using Only42 = cx::Bounded<std::int16_t, 42, 42>;
    if (Only42::make(41).has_value() || Only42::make(43).has_value())
        return false;
    auto o42 = Only42::make(42u);
    if (!o42 || o42->value() != 42)
        return false;

    // try_cast
    if (cx::try_cast<unsigned>(-1).has_value())
        return false;
    if (cx::try_cast<std::int8_t>(128u).has_value())
        return false;
    auto c1 = cx::try_cast<std::int8_t>(127u);
    if (!c1 || *c1 != 127)
        return false;
    auto c2 = cx::try_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (!c2 || *c2 != 9223372036854775807ULL)
        return false;

    // try_add/sub/mul/div/mod/shl
    constexpr int imax = std::numeric_limits<int>::max();
    constexpr int imin = std::numeric_limits<int>::min();
    if (auto r = cx::try_add(imax, 1); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_sub(imin, 1); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_mul(imin, -1); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_div(imin, -1); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_mod(imin, -1); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_div(10, 0); r || r.error().code() != "cx.core.division_by_zero")
        return false;
    if (auto r = cx::try_mod(10, 0); r || r.error().code() != "cx.core.division_by_zero")
        return false;
    if (auto r = cx::try_shl(-1, 0); r || r.error().code() != "cx.core.invalid_shift")
        return false;
    if (auto r = cx::try_shl(0, 32); r || r.error().code() != "cx.core.invalid_shift")
        return false;
    if (auto r = cx::try_shl(1, -1); r || r.error().code() != "cx.core.invalid_shift")
        return false;
    if (auto r = cx::try_shl(1, 31); r || r.error().code() != "cx.core.overflow")
        return false;
    if (auto r = cx::try_shl(1, 30); !r || *r != (1 << 30))
        return false;
    if (auto r = cx::try_shl(1u, 31); !r || *r != (1u << 31))
        return false;

    // Static at, dynamic try_at, slice in constexpr.
    std::array<int, 4> arr{10, 20, 30, 40};
    using Idx4 = cx::Bounded<int, 0, 3>;
    auto i2 = Idx4::make(2);
    if (!i2)
        return false;
    cx::at(arr, *i2) = 35;
    const auto &carr = arr;
    if (cx::at(carr, *i2) != 35)
        return false;

    int raw_arr[4] = {1, 2, 3, 4};
    if (cx::at(raw_arr, *i2) != 3)
        return false;
    if (cx::at(std::span<const int, 4>(carr), *i2) != 35)
        return false;
    if (cx::at(cx::span<const int, 4>(carr), *i2) != 35)
        return false;

    auto ta = cx::try_at(carr, *i2);
    if (!ta || ta->get() != 35)
        return false;
    if (cx::try_at(carr, -1).has_value() || cx::try_at(carr, 4).has_value())
        return false;

    auto sl = cx::slice(carr, 1, 2);
    if (!sl || sl->size() != 2 || (*sl)[0] != 20 || (*sl)[1] != 35)
        return false;
    auto tail = cx::slice(carr, 4, 0);
    if (!tail || !tail->empty())
        return false;
    if (cx::slice(carr, 4, 1).has_value())
        return false;
    if (cx::slice(carr, std::numeric_limits<std::size_t>::max(), 1).has_value())
        return false;
    if (cx::slice(carr, 2, std::numeric_limits<std::size_t>::max()).has_value())
        return false;

    // Existing safety.hpp APIs remain unchanged and usable alongside core/bounded.hpp.
    if (cx::checked_add(1, 2) != 3 || cx::saturating_add(std::uint8_t{250}, std::uint8_t{20}) != 255 ||
        cx::wrapping_add(std::uint8_t{255}, std::uint8_t{1}) != 0)
        return false;

    return true;
}

static_assert(test_constexpr_all());

// --- Pure ISO C++23 128-bit unsigned reference helper for 64-bit checks ---

struct U128 {
    std::uint64_t hi = 0;
    std::uint64_t lo = 0;

    constexpr bool operator==(const U128 &) const noexcept = default;
    constexpr auto operator<=>(const U128 &) const noexcept = default;
};

constexpr U128 u128_from(std::uint64_t v) noexcept { return {0, v}; }

constexpr U128 u128_add(U128 a, U128 b) noexcept {
    std::uint64_t lo = a.lo + b.lo;
    std::uint64_t carry = (lo < a.lo) ? 1u : 0u;
    return {a.hi + b.hi + carry, lo};
}

constexpr U128 u128_sub(U128 a, U128 b) noexcept {
    std::uint64_t borrow = (a.lo < b.lo) ? 1u : 0u;
    return {a.hi - b.hi - borrow, a.lo - b.lo};
}

constexpr U128 u128_mul64(std::uint64_t a, std::uint64_t b) noexcept {
    const std::uint64_t a_lo = a & 0xffffffffULL;
    const std::uint64_t a_hi = a >> 32;
    const std::uint64_t b_lo = b & 0xffffffffULL;
    const std::uint64_t b_hi = b >> 32;

    const std::uint64_t p0 = a_lo * b_lo;
    const std::uint64_t p1 = a_lo * b_hi;
    const std::uint64_t p2 = a_hi * b_lo;
    const std::uint64_t p3 = a_hi * b_hi;

    const std::uint64_t mid = (p0 >> 32) + (p1 & 0xffffffffULL) + (p2 & 0xffffffffULL);
    const std::uint64_t hi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    const std::uint64_t lo = (p0 & 0xffffffffULL) | (mid << 32);
    return {hi, lo};
}

constexpr U128 u128_shl(std::uint64_t x, unsigned n) noexcept {
    if (n == 0)
        return {0, x};
    if (n < 64)
        return {x >> (64 - n), x << n};
    return {x << (n - 64), 0};
}

// Signed 128-bit magnitude + sign for exact 64-bit signed arithmetic oracle.
struct S128 {
    bool neg = false; // false for 0
    U128 mag{};
};

constexpr U128 abs_i64(std::int64_t x) noexcept {
    if (x >= 0)
        return u128_from(static_cast<std::uint64_t>(x));
    return u128_from(static_cast<std::uint64_t>(-(x + 1)) + 1ULL);
}

constexpr S128 s128_from(std::int64_t x) noexcept { return {x < 0, abs_i64(x)}; }

constexpr S128 s128_add(S128 a, S128 b) noexcept {
    if (a.neg == b.neg)
        return {a.neg && (a.mag != U128{} || b.mag != U128{}), u128_add(a.mag, b.mag)};
    if (a.mag == b.mag)
        return {false, {0, 0}};
    if (a.mag > b.mag)
        return {a.neg, u128_sub(a.mag, b.mag)};
    return {b.neg, u128_sub(b.mag, a.mag)};
}

constexpr S128 s128_sub(S128 a, S128 b) noexcept {
    S128 nb{!b.neg && b.mag != U128{}, b.mag};
    return s128_add(a, nb);
}

constexpr S128 s128_mul64(std::int64_t a, std::int64_t b) noexcept {
    if (a == 0 || b == 0)
        return {false, {0, 0}};
    return {(a < 0) != (b < 0), u128_mul64(abs_i64(a).lo, abs_i64(b).lo)};
}

constexpr bool s128_to_i64(S128 v, std::int64_t &out) noexcept {
    if (!v.neg) {
        if (v.mag.hi != 0 || v.mag.lo > 0x7fffffffffffffffULL)
            return false;
        out = static_cast<std::int64_t>(v.mag.lo);
        return true;
    }
    constexpr U128 min_mag{0, 0x8000000000000000ULL};
    if (v.mag > min_mag)
        return false;
    if (v.mag == min_mag) {
        out = std::numeric_limits<std::int64_t>::min();
        return true;
    }
    out = -static_cast<std::int64_t>(v.mag.lo);
    return true;
}

std::uint64_t g_checks = 0;

void fail_at(const char *msg, int line) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, msg);
    std::exit(1);
}

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if (!(cond))                                                                               \
            fail_at(#cond, __LINE__);                                                              \
    } while (false)

// Exhaustive 8-bit arithmetic and shift tests against exact int64_t math.
template <cx::integer T> void test_exhaustive_8bit() {
    constexpr std::int64_t tmin = static_cast<std::int64_t>(std::numeric_limits<T>::min());
    constexpr std::int64_t tmax = static_cast<std::int64_t>(std::numeric_limits<T>::max());

    for (std::int64_t x = tmin; x <= tmax; ++x) {
        const T a = static_cast<T>(x);
        for (std::int64_t y = tmin; y <= tmax; ++y) {
            const T b = static_cast<T>(y);

            // add
            {
                const std::int64_t expected = x + y;
                const auto res = cx::try_add(a, b);
                if (expected < tmin || expected > tmax) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == expected);
                }
            }
            // sub
            {
                const std::int64_t expected = x - y;
                const auto res = cx::try_sub(a, b);
                if (expected < tmin || expected > tmax) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == expected);
                }
            }
            // mul
            {
                const std::int64_t expected = x * y;
                const auto res = cx::try_mul(a, b);
                if (expected < tmin || expected > tmax) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == expected);
                }
            }
            // div
            {
                const auto res = cx::try_div(a, b);
                if (y == 0) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::division_by_zero &&
                          res.error().code() == "cx.core.division_by_zero");
                } else if (std::is_signed_v<T> && x == tmin && y == -1) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == x / y);
                }
            }
            // mod
            {
                const auto res = cx::try_mod(a, b);
                if (y == 0) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::division_by_zero &&
                          res.error().code() == "cx.core.division_by_zero");
                } else if (std::is_signed_v<T> && x == tmin && y == -1) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == x % y);
                }
            }
        }

        // Exhaustive shifts across signed and unsigned shift counts.
        for (int s = -16; s <= 24; ++s) {
            const auto res = cx::try_shl(a, s);
            if (s < 0 || s >= 8 || x < 0) {
                CHECK(!res && res.error().kind() == cx::ErrorCode::invalid_shift &&
                      res.error().code() == "cx.core.invalid_shift");
            } else {
                const std::int64_t expected = x << s;
                if (expected > tmax) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow &&
                          res.error().code() == "cx.core.overflow");
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == expected);
                }
            }
        }
        for (std::uint8_t s = 0; s <= 16; ++s) {
            const auto res = cx::try_shl(a, s);
            if (s >= 8 || x < 0) {
                CHECK(!res && res.error().kind() == cx::ErrorCode::invalid_shift);
            } else {
                const std::int64_t expected = x << s;
                if (expected > tmax) {
                    CHECK(!res && res.error().kind() == cx::ErrorCode::overflow);
                } else {
                    CHECK(res && static_cast<std::int64_t>(*res) == expected);
                }
            }
        }
    }
}

template <cx::integer T, T Lo, T Hi> void test_bounded_sweep_8bit() {
    using B = cx::Bounded<T, Lo, Hi>;
    constexpr std::int64_t lo = static_cast<std::int64_t>(Lo);
    constexpr std::int64_t hi = static_cast<std::int64_t>(Hi);

    for (std::int16_t raw = -300; raw <= 300; ++raw) {
        const auto res = B::make(raw);
        if (raw < lo || raw > hi) {
            CHECK(!res && res.error().code() == "cx.core.out_of_range");
        } else {
            CHECK(res && static_cast<std::int64_t>(res->value()) == raw);
        }
    }
    for (int raw = 0; raw <= 255; ++raw) {
        const auto u = static_cast<std::uint8_t>(raw);
        const auto res = B::make(u);
        if (raw < lo || raw > hi) {
            CHECK(!res && res.error().code() == "cx.core.out_of_range");
        } else {
            CHECK(res && static_cast<std::int64_t>(res->value()) == raw);
        }
    }
    for (int raw = -128; raw <= 127; ++raw) {
        const auto s = static_cast<std::int8_t>(raw);
        const auto res = B::make(s);
        if (raw < lo || raw > hi) {
            CHECK(!res && res.error().code() == "cx.core.out_of_range");
        } else {
            CHECK(res && static_cast<std::int64_t>(res->value()) == raw);
        }
    }
}

// Wide 16/32-bit boundary and PRNG tests against exact int64_t oracle.
template <cx::integer T> void test_mid_width() {
    constexpr std::int64_t tmin = static_cast<std::int64_t>(std::numeric_limits<T>::min());
    constexpr std::int64_t tmax = static_cast<std::int64_t>(std::numeric_limits<T>::max());
    constexpr int width = std::numeric_limits<std::make_unsigned_t<T>>::digits;

    std::vector<T> vals;
    auto push = [&](std::int64_t v) {
        if (v >= tmin && v <= tmax)
            vals.push_back(static_cast<T>(v));
    };
    push(tmin);
    push(tmin + 1);
    push(tmin + 2);
    push(tmin / 2 - 1);
    push(tmin / 2);
    push(tmin / 2 + 1);
    push(-256);
    push(-128);
    push(-2);
    push(-1);
    push(0);
    push(1);
    push(2);
    push(127);
    push(255);
    push(256);
    push(tmax / 2 - 1);
    push(tmax / 2);
    push(tmax / 2 + 1);
    push(tmax - 2);
    push(tmax - 1);
    push(tmax);
    // Square-root boundary values for multiplication.
    if constexpr (sizeof(T) == 2) {
        for (std::int64_t k : {-182, -181, -180, 180, 181, 182, 255, 256, 257})
            push(k);
    } else if constexpr (sizeof(T) == 4) {
        for (std::int64_t k : {-46342LL, -46341LL, -46340LL, 46340LL, 46341LL, 46342LL,
                               65535LL, 65536LL, 65537LL})
            push(k);
    }

    // Deterministic SplitMix64 samples.
    std::uint64_t state = 0x9e3779b97f4a7c15ULL ^ static_cast<std::uint64_t>(width);
    for (int i = 0; i < 64; ++i) {
        state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z = z ^ (z >> 31);
        vals.push_back(static_cast<T>(z));
    }

    for (T a : vals) {
        if constexpr (std::is_unsigned_v<T>) {
            const std::uint64_t x = static_cast<std::uint64_t>(a);
            const std::uint64_t umax = static_cast<std::uint64_t>(tmax);
            for (T b : vals) {
                const std::uint64_t y = static_cast<std::uint64_t>(b);

                auto radd = cx::try_add(a, b);
                if (x + y > umax)
                    CHECK(!radd && radd.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(radd && static_cast<std::uint64_t>(*radd) == x + y);

                auto rsub = cx::try_sub(a, b);
                if (x < y)
                    CHECK(!rsub && rsub.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rsub && static_cast<std::uint64_t>(*rsub) == x - y);

                auto rmul = cx::try_mul(a, b);
                if (x * y > umax)
                    CHECK(!rmul && rmul.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rmul && static_cast<std::uint64_t>(*rmul) == x * y);

                auto rdiv = cx::try_div(a, b);
                if (y == 0)
                    CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::division_by_zero);
                else
                    CHECK(rdiv && static_cast<std::uint64_t>(*rdiv) == x / y);

                auto rmod = cx::try_mod(a, b);
                if (y == 0)
                    CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::division_by_zero);
                else
                    CHECK(rmod && static_cast<std::uint64_t>(*rmod) == x % y);
            }
        } else {
            const std::int64_t x = static_cast<std::int64_t>(a);
            for (T b : vals) {
                const std::int64_t y = static_cast<std::int64_t>(b);

                auto radd = cx::try_add(a, b);
                if (x + y < tmin || x + y > tmax)
                    CHECK(!radd && radd.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(radd && static_cast<std::int64_t>(*radd) == x + y);

                auto rsub = cx::try_sub(a, b);
                if (x - y < tmin || x - y > tmax)
                    CHECK(!rsub && rsub.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rsub && static_cast<std::int64_t>(*rsub) == x - y);

                auto rmul = cx::try_mul(a, b);
                if (x * y < tmin || x * y > tmax)
                    CHECK(!rmul && rmul.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rmul && static_cast<std::int64_t>(*rmul) == x * y);

                auto rdiv = cx::try_div(a, b);
                if (y == 0)
                    CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::division_by_zero);
                else if (x == tmin && y == -1)
                    CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rdiv && static_cast<std::int64_t>(*rdiv) == x / y);

                auto rmod = cx::try_mod(a, b);
                if (y == 0)
                    CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::division_by_zero);
                else if (x == tmin && y == -1)
                    CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rmod && static_cast<std::int64_t>(*rmod) == x % y);
            }
        }

        const std::int64_t x = static_cast<std::int64_t>(a);
        for (int s : {-2, -1, 0, 1, 2, width - 2, width - 1, width, width + 1, 64}) {
            auto rshl = cx::try_shl(a, s);
            if (s < 0 || s >= width || x < 0) {
                CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::invalid_shift);
            } else {
                const U128 exact = u128_shl(static_cast<std::uint64_t>(x), static_cast<unsigned>(s));
                if (exact.hi != 0 || exact.lo > static_cast<std::uint64_t>(tmax))
                    CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rshl && static_cast<std::uint64_t>(*rshl) == exact.lo);
            }
        }
    }
}

void test_64bit_boundaries() {
    // Signed 64-bit against S128 oracle.
    constexpr std::int64_t imin = std::numeric_limits<std::int64_t>::min();
    constexpr std::int64_t imax = std::numeric_limits<std::int64_t>::max();
    std::vector<std::int64_t> svals{
        imin,          imin + 1,       imin + 2,       imin / 2 - 1,   imin / 2,
        imin / 2 + 1,  -3037000500LL,  -3037000499LL,  -3037000498LL,  -65536LL,
        -2LL,          -1LL,           0LL,            1LL,            2LL,
        65536LL,       3037000498LL,   3037000499LL,   3037000500LL,   imax / 2 - 1,
        imax / 2,      imax / 2 + 1,   imax - 2,       imax - 1,       imax,
    };
    std::uint64_t state = 0x123456789abcdef0ULL;
    for (int i = 0; i < 64; ++i) {
        state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z = z ^ (z >> 31);
        svals.push_back(static_cast<std::int64_t>(z));
    }

    for (std::int64_t a : svals) {
        for (std::int64_t b : svals) {
            std::int64_t expected = 0;

            auto radd = cx::try_add(a, b);
            if (!s128_to_i64(s128_add(s128_from(a), s128_from(b)), expected))
                CHECK(!radd && radd.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(radd && *radd == expected);

            auto rsub = cx::try_sub(a, b);
            if (!s128_to_i64(s128_sub(s128_from(a), s128_from(b)), expected))
                CHECK(!rsub && rsub.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rsub && *rsub == expected);

            auto rmul = cx::try_mul(a, b);
            if (!s128_to_i64(s128_mul64(a, b), expected))
                CHECK(!rmul && rmul.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rmul && *rmul == expected);

            auto rdiv = cx::try_div(a, b);
            if (b == 0)
                CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::division_by_zero);
            else if (a == imin && b == -1)
                CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rdiv && *rdiv == a / b);

            auto rmod = cx::try_mod(a, b);
            if (b == 0)
                CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::division_by_zero);
            else if (a == imin && b == -1)
                CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rmod && *rmod == a % b);
        }

        for (int s : {-64, -1, 0, 1, 2, 31, 61, 62, 63, 64, 128}) {
            auto rshl = cx::try_shl(a, s);
            if (s < 0 || s >= 64 || a < 0) {
                CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::invalid_shift);
            } else {
                const U128 exact = u128_shl(static_cast<std::uint64_t>(a), static_cast<unsigned>(s));
                if (exact.hi != 0 || exact.lo > static_cast<std::uint64_t>(imax))
                    CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rshl && static_cast<std::uint64_t>(*rshl) == exact.lo);
            }
        }
        CHECK(!cx::try_shl(a, std::numeric_limits<std::uint64_t>::max()).has_value());
        CHECK(!cx::try_shl(a, std::numeric_limits<std::int64_t>::min()).has_value());
    }

    // Unsigned 64-bit against U128 oracle.
    constexpr std::uint64_t umax = std::numeric_limits<std::uint64_t>::max();
    std::vector<std::uint64_t> uvals{
        0ULL,
        1ULL,
        2ULL,
        65535ULL,
        65536ULL,
        4294967295ULL,
        4294967296ULL,
        4294967297ULL,
        0x7fffffffffffffffULL,
        0x8000000000000000ULL,
        0x8000000000000001ULL,
        umax - 2,
        umax - 1,
        umax,
    };
    for (int i = 0; i < 64; ++i) {
        state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z = z ^ (z >> 31);
        uvals.push_back(z);
    }

    for (std::uint64_t a : uvals) {
        for (std::uint64_t b : uvals) {
            auto radd = cx::try_add(a, b);
            const U128 sum = u128_add(u128_from(a), u128_from(b));
            if (sum.hi != 0)
                CHECK(!radd && radd.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(radd && *radd == sum.lo);

            auto rsub = cx::try_sub(a, b);
            if (a < b)
                CHECK(!rsub && rsub.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rsub && *rsub == a - b);

            auto rmul = cx::try_mul(a, b);
            const U128 prod = u128_mul64(a, b);
            if (prod.hi != 0)
                CHECK(!rmul && rmul.error().kind() == cx::ErrorCode::overflow);
            else
                CHECK(rmul && *rmul == prod.lo);

            auto rdiv = cx::try_div(a, b);
            if (b == 0)
                CHECK(!rdiv && rdiv.error().kind() == cx::ErrorCode::division_by_zero);
            else
                CHECK(rdiv && *rdiv == a / b);

            auto rmod = cx::try_mod(a, b);
            if (b == 0)
                CHECK(!rmod && rmod.error().kind() == cx::ErrorCode::division_by_zero);
            else
                CHECK(rmod && *rmod == a % b);
        }

        for (int s : {-64, -1, 0, 1, 2, 31, 62, 63, 64, 128}) {
            auto rshl = cx::try_shl(a, s);
            if (s < 0 || s >= 64) {
                CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::invalid_shift);
            } else {
                const U128 exact = u128_shl(a, static_cast<unsigned>(s));
                if (exact.hi != 0)
                    CHECK(!rshl && rshl.error().kind() == cx::ErrorCode::overflow);
                else
                    CHECK(rshl && *rshl == exact.lo);
            }
        }
    }
}

void test_cross_signedness_casts_and_bounds() {
    // Negative signed -> unsigned must fail without narrowing.
    CHECK(!cx::try_cast<std::uint8_t>(std::int8_t{-1}).has_value());
    CHECK(!cx::try_cast<std::uint8_t>(std::int64_t{-1}).has_value());
    CHECK(!cx::try_cast<std::uint64_t>(std::int64_t{-1}).has_value());
    CHECK(!cx::try_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::min()).has_value());
    CHECK(!cx::try_cast<unsigned>(-1).has_value());

    // Large unsigned -> signed must fail without wrap-around.
    CHECK(!cx::try_cast<std::int8_t>(std::uint8_t{128}).has_value());
    CHECK(!cx::try_cast<std::int8_t>(std::uint64_t{256}).has_value());
    CHECK(!cx::try_cast<std::int32_t>(std::uint32_t{0x80000000U}).has_value());
    CHECK(!cx::try_cast<std::int64_t>(std::uint64_t{0x8000000000000000ULL}).has_value());
    CHECK(!cx::try_cast<std::int64_t>(std::numeric_limits<std::uint64_t>::max()).has_value());

    // Exact boundary values succeed.
    auto u64_from_i64_max = cx::try_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    CHECK(u64_from_i64_max && *u64_from_i64_max == 0x7fffffffffffffffULL);
    auto i64_from_u64_max_signed = cx::try_cast<std::int64_t>(0x7fffffffffffffffULL);
    CHECK(i64_from_u64_max_signed &&
          *i64_from_u64_max_signed == std::numeric_limits<std::int64_t>::max());

    // Full-width Bounded ranges with cross-signedness inputs.
    using FullI64 = cx::Bounded<std::int64_t, std::numeric_limits<std::int64_t>::min(),
                                std::numeric_limits<std::int64_t>::max()>;
    CHECK(FullI64::make(std::numeric_limits<std::int64_t>::min()).has_value());
    CHECK(FullI64::make(0x7fffffffffffffffULL).has_value());
    CHECK(!FullI64::make(0x8000000000000000ULL).has_value());
    CHECK(!FullI64::make(std::numeric_limits<std::uint64_t>::max()).has_value());

    using FullU64 = cx::Bounded<std::uint64_t, 0ULL, std::numeric_limits<std::uint64_t>::max()>;
    CHECK(FullU64::make(std::numeric_limits<std::uint64_t>::max()).has_value());
    CHECK(FullU64::make(0).has_value());
    CHECK(!FullU64::make(-1).has_value());
    CHECK(!FullU64::make(std::numeric_limits<std::int64_t>::min()).has_value());

    // No narrowing before validation: 256 as int would narrow to 0 in uint8_t!
    using ByteSlot = cx::Bounded<std::uint8_t, 0, 10>;
    CHECK(!ByteSlot::make(256).has_value());
    CHECK(!ByteSlot::make(257).has_value());
    CHECK(!ByteSlot::make(-256).has_value());
    CHECK(!ByteSlot::make(std::uint64_t{0x100000000ULL}).has_value());
    auto b5 = ByteSlot::make(std::int64_t{5});
    CHECK(b5 && b5->value() == 5);
}

void test_indexing_and_slicing_runtime() {
    // Static at with mutation and const observation.
    std::array<int, 5> arr{10, 20, 30, 40, 50};
    using Idx5 = cx::Bounded<int, 0, 4>;
    auto idx3 = Idx5::make(3);
    CHECK(idx3.has_value());
    cx::at(arr, *idx3) = 333;
    const auto &carr = arr;
    CHECK(cx::at(carr, *idx3) == 333);

    int raw[5] = {1, 2, 3, 4, 5};
    cx::at(raw, *idx3) = 44;
    CHECK(raw[3] == 44);
    CHECK(cx::at(std::span<const int, 5>(raw), *idx3) == 44);
    CHECK(cx::at(cx::span<int, 5>(raw), *idx3) == 44);

    // Dynamic try_at: re-checks after resize/shrink, preserves reference identity & constness.
    std::vector<int> vec{100, 200, 300, 400};
    auto slot = cx::Bounded<unsigned, 0, 99>::make(3);
    CHECK(slot.has_value());

    auto cell = cx::try_at(vec, *slot);
    CHECK(cell && cell->get() == 400);
    cell->get() = 444;
    CHECK(vec[3] == 444);

    // Shrink container: same valid Bounded slot MUST now fail dynamically!
    vec.resize(2);
    auto stale = cx::try_at(vec, *slot);
    CHECK(!stale && stale.error().code() == "cx.core.out_of_range");
    vec.clear();
    CHECK(!cx::try_at(vec, 0).has_value());
    CHECK(!cx::try_at(vec, -1).has_value());

    // Non-contiguous random access (std::deque) and string/string_view.
    std::deque<int> dq{7, 8, 9};
    auto d1 = cx::try_at(dq, 1);
    CHECK(d1 && d1->get() == 8);
    d1->get() = 88;
    CHECK(dq[1] == 88);
    CHECK(!cx::try_at(dq, -1).has_value());
    CHECK(!cx::try_at(dq, 3).has_value());
    CHECK(!cx::try_at(dq, std::numeric_limits<std::uint64_t>::max()).has_value());
    CHECK(!cx::try_at(dq, std::numeric_limits<std::int64_t>::min()).has_value());

    const std::string text = "hello";
    auto ch = cx::try_at(text, 4);
    CHECK(ch && ch->get() == 'o');
    CHECK(!cx::try_at(std::string_view(text), 5).has_value());

    // Exhaustive small-domain slice verification for lengths 0, 1, 5.
    for (std::size_t len : {std::size_t{0}, std::size_t{1}, std::size_t{5}}) {
        std::vector<int> data(len);
        for (std::size_t i = 0; i < len; ++i)
            data[i] = static_cast<int>(i * 10 + 1);
        const auto &cdata = data;

        for (int off = -2; off <= 8; ++off) {
            for (int cnt = -2; cnt <= 8; ++cnt) {
                auto res = cx::slice(cdata, off, cnt);
                const bool valid = off >= 0 && cnt >= 0 &&
                                   static_cast<std::size_t>(off) <= len &&
                                   static_cast<std::size_t>(cnt) <= len - static_cast<std::size_t>(off);
                if (!valid) {
                    CHECK(!res && res.error().code() == "cx.core.out_of_range");
                } else {
                    CHECK(res && res->size() == static_cast<std::size_t>(cnt));
                    for (std::size_t k = 0; k < res->size(); ++k)
                        CHECK((*res)[k] == cdata[static_cast<std::size_t>(off) + k]);
                }
            }
        }

        // Wrap-around offset + count attacks.
        constexpr std::size_t smax = std::numeric_limits<std::size_t>::max();
        CHECK(!cx::slice(cdata, smax, 0).has_value());
        CHECK(!cx::slice(cdata, smax, 1).has_value());
        CHECK(!cx::slice(cdata, 0, smax).has_value());
        if (len > 0)
            CHECK(!cx::slice(cdata, 1, smax).has_value());
        CHECK(!cx::slice(cdata, smax, smax).has_value());
    }

    // Slice with Bounded arguments and mutable write-through.
    std::vector<int> mut{1, 2, 3, 4, 5};
    auto boff = cx::Bounded<int, 0, 5>::make(1);
    auto bcnt = cx::Bounded<int, 0, 5>::make(3);
    CHECK(boff && bcnt);
    auto s = cx::slice(mut, *boff, *bcnt);
    CHECK(s && s->size() == 3);
    (*s)[1] = 99;
    CHECK(mut[2] == 99);

    cx::span<int> cxs(mut);
    auto s2 = cx::slice(cxs, 2, 2);
    CHECK(s2 && s2->size() == 2 && (*s2)[0] == 99 && (*s2)[1] == 4);
}

} // namespace

// --- Regression: try_at noexcept must match lvalue iterator indexing & materialization ---

namespace iter_regression {

struct LvalueIndexThrow {
    std::ptrdiff_t index;
};

class RefQualIter {
    int *ptr_ = nullptr;

  public:
    using iterator_category = std::random_access_iterator_tag;
    using iterator_concept = std::random_access_iterator_tag;
    using value_type = int;
    using difference_type = std::ptrdiff_t;

    constexpr RefQualIter() noexcept = default;
    constexpr explicit RefQualIter(int *p) noexcept : ptr_(p) {}

    constexpr int &operator*() const noexcept { return *ptr_; }
    // Rvalue indexing is noexcept, but lvalue indexing can throw.
    constexpr int &operator[](difference_type n) const && noexcept { return ptr_[n]; }
    int &operator[](difference_type n) const & { throw LvalueIndexThrow{n}; }
    int &operator[](difference_type n) & { throw LvalueIndexThrow{n}; }

    constexpr RefQualIter &operator++() noexcept {
        ++ptr_;
        return *this;
    }
    constexpr RefQualIter operator++(int) noexcept {
        auto copy = *this;
        ++ptr_;
        return copy;
    }
    constexpr RefQualIter &operator--() noexcept {
        --ptr_;
        return *this;
    }
    constexpr RefQualIter operator--(int) noexcept {
        auto copy = *this;
        --ptr_;
        return copy;
    }
    constexpr RefQualIter &operator+=(difference_type n) noexcept {
        ptr_ += n;
        return *this;
    }
    constexpr RefQualIter &operator-=(difference_type n) noexcept {
        ptr_ -= n;
        return *this;
    }
    friend constexpr RefQualIter operator+(RefQualIter it, difference_type n) noexcept {
        return RefQualIter(it.ptr_ + n);
    }
    friend constexpr RefQualIter operator+(difference_type n, RefQualIter it) noexcept {
        return RefQualIter(it.ptr_ + n);
    }
    friend constexpr RefQualIter operator-(RefQualIter it, difference_type n) noexcept {
        return RefQualIter(it.ptr_ - n);
    }
    friend constexpr difference_type operator-(RefQualIter a, RefQualIter b) noexcept {
        return a.ptr_ - b.ptr_;
    }
    friend constexpr bool operator==(RefQualIter a, RefQualIter b) noexcept = default;
    friend constexpr auto operator<=>(RefQualIter a, RefQualIter b) noexcept = default;
};

struct RefQualRange {
    std::array<int, 3> data{11, 22, 33};
    RefQualIter begin() noexcept { return RefQualIter(data.data()); }
    RefQualIter end() noexcept { return RefQualIter(data.data() + data.size()); }
    std::size_t size() const noexcept { return data.size(); }
};

static_assert(std::random_access_iterator<RefQualIter>);
static_assert(std::ranges::random_access_range<RefQualRange &>);
static_assert(std::ranges::sized_range<RefQualRange &>);
static_assert(noexcept(std::ranges::begin(std::declval<RefQualRange &>())[std::ptrdiff_t{0}]));
static_assert(!noexcept(cx::try_at(std::declval<RefQualRange &>(), 0)));

struct IterCopyThrow {};

class ThrowingCopyIter {
    int *ptr_ = nullptr;
    bool throw_on_copy_ = false;

  public:
    using iterator_category = std::random_access_iterator_tag;
    using iterator_concept = std::random_access_iterator_tag;
    using value_type = int;
    using difference_type = std::ptrdiff_t;

    constexpr ThrowingCopyIter() noexcept = default;
    constexpr ThrowingCopyIter(int *p, bool throw_on_copy) noexcept
        : ptr_(p), throw_on_copy_(throw_on_copy) {}
    ThrowingCopyIter(const ThrowingCopyIter &other)
        : ptr_(other.ptr_), throw_on_copy_(other.throw_on_copy_) {
        if (throw_on_copy_)
            throw IterCopyThrow{};
    }
    ThrowingCopyIter(ThrowingCopyIter &&other) noexcept = default;
    ThrowingCopyIter &operator=(const ThrowingCopyIter &) = default;
    ThrowingCopyIter &operator=(ThrowingCopyIter &&) noexcept = default;

    int &operator*() const noexcept { return *ptr_; }
    int &operator[](difference_type n) const noexcept { return ptr_[n]; }
    ThrowingCopyIter &operator++() noexcept {
        ++ptr_;
        return *this;
    }
    ThrowingCopyIter operator++(int) {
        auto copy = *this;
        ++ptr_;
        return copy;
    }
    ThrowingCopyIter &operator--() noexcept {
        --ptr_;
        return *this;
    }
    ThrowingCopyIter operator--(int) {
        auto copy = *this;
        --ptr_;
        return copy;
    }
    ThrowingCopyIter &operator+=(difference_type n) noexcept {
        ptr_ += n;
        return *this;
    }
    ThrowingCopyIter &operator-=(difference_type n) noexcept {
        ptr_ -= n;
        return *this;
    }
    friend ThrowingCopyIter operator+(ThrowingCopyIter it, difference_type n) noexcept {
        return ThrowingCopyIter(it.ptr_ + n, false);
    }
    friend ThrowingCopyIter operator+(difference_type n, ThrowingCopyIter it) noexcept {
        return ThrowingCopyIter(it.ptr_ + n, false);
    }
    friend ThrowingCopyIter operator-(ThrowingCopyIter it, difference_type n) noexcept {
        return ThrowingCopyIter(it.ptr_ - n, false);
    }
    friend difference_type operator-(ThrowingCopyIter a, ThrowingCopyIter b) noexcept {
        return a.ptr_ - b.ptr_;
    }
    friend bool operator==(ThrowingCopyIter a, ThrowingCopyIter b) noexcept {
        return a.ptr_ == b.ptr_;
    }
    friend auto operator<=>(ThrowingCopyIter a, ThrowingCopyIter b) noexcept {
        return a.ptr_ <=> b.ptr_;
    }
};

struct ThrowingCopyRange {
    std::array<int, 2> data{5, 6};
    ThrowingCopyIter first;
    ThrowingCopyRange() : first(data.data(), true) {}
    // Returning an lvalue iterator forces copy-initialization in `auto it = ranges::begin(range)`.
    ThrowingCopyIter &begin() noexcept { return first; }
    ThrowingCopyIter end() noexcept { return ThrowingCopyIter(data.data() + data.size(), false); }
    std::size_t size() const noexcept { return data.size(); }
};

static_assert(std::random_access_iterator<ThrowingCopyIter>);
static_assert(std::ranges::random_access_range<ThrowingCopyRange &>);
static_assert(std::ranges::sized_range<ThrowingCopyRange &>);
static_assert(noexcept(std::declval<ThrowingCopyRange &>().begin()));
static_assert(noexcept(std::declval<ThrowingCopyIter &>()[std::ptrdiff_t{0}]));
static_assert(!noexcept(cx::try_at(std::declval<ThrowingCopyRange &>(), 0)));

void test_try_at_throwing_iterators() {
    RefQualRange rq;
    auto oob = cx::try_at(rq, 3);
    CHECK(!oob && oob.error().code() == "cx.core.out_of_range");

    bool caught_index = false;
    try {
        auto res = cx::try_at(rq, 1);
        (void)res;
        CHECK(false);
    } catch (const LvalueIndexThrow &ex) {
        caught_index = (ex.index == 1);
    }
    CHECK(caught_index);

    ThrowingCopyRange tc;
    auto tc_oob = cx::try_at(tc, -1);
    CHECK(!tc_oob && tc_oob.error().code() == "cx.core.out_of_range");

    bool caught_copy = false;
    try {
        auto res = cx::try_at(tc, 0);
        (void)res;
        CHECK(false);
    } catch (const IterCopyThrow &) {
        caught_copy = true;
    }
    CHECK(caught_copy);
}

} // namespace iter_regression

int main() {
    test_exhaustive_8bit<std::int8_t>();
    test_exhaustive_8bit<std::uint8_t>();

    test_bounded_sweep_8bit<std::int8_t, -128, 127>();
    test_bounded_sweep_8bit<std::int8_t, -128, -128>();
    test_bounded_sweep_8bit<std::int8_t, 0, 0>();
    test_bounded_sweep_8bit<std::int8_t, 127, 127>();
    test_bounded_sweep_8bit<std::int8_t, -10, 10>();
    test_bounded_sweep_8bit<std::int8_t, 0, 99>();
    test_bounded_sweep_8bit<std::uint8_t, 0, 255>();
    test_bounded_sweep_8bit<std::uint8_t, 0, 0>();
    test_bounded_sweep_8bit<std::uint8_t, 255, 255>();
    test_bounded_sweep_8bit<std::uint8_t, 10, 200>();

    test_mid_width<std::int16_t>();
    test_mid_width<std::uint16_t>();
    test_mid_width<std::int32_t>();
    test_mid_width<std::uint32_t>();

    test_64bit_boundaries();
    test_cross_signedness_casts_and_bounds();
    test_indexing_and_slicing_runtime();
    iter_regression::test_try_at_throwing_iterators();

    std::printf("PASS core_bounded_test checks=%llu\n",
                static_cast<unsigned long long>(g_checks));
    return 0;
}
