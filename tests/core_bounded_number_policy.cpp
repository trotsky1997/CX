// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/core/bounded_number_policy.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace {

using Policy = cx::BoundedNumberPolicy;
using Small = cx::Bounded<int, -10, 10>;
using Signed = std::int64_t;
using Unsigned = std::uint64_t;
using FullSigned = cx::Bounded<Signed, std::numeric_limits<Signed>::min(),
                              std::numeric_limits<Signed>::max()>;
using FullUnsigned = cx::Bounded<Unsigned, 0, std::numeric_limits<Unsigned>::max()>;

constexpr bool conversion_boundaries() {
    constexpr auto umax = std::numeric_limits<Unsigned>::max();
    constexpr auto smin = std::numeric_limits<Signed>::min();
    constexpr auto smax = std::numeric_limits<Signed>::max();
    auto lo = cx::bounded_cast<Small>(-10);
    auto hi = cx::bounded_cast<Small>(10U);
    auto negative = cx::bounded_cast<FullUnsigned>(smin);
    auto too_large = cx::bounded_cast<FullSigned>(umax);
    auto clamped_lo = cx::bounded_cast<FullUnsigned>(smin, Policy::saturate);
    auto clamped_hi = cx::bounded_cast<FullSigned>(umax, Policy::saturate);
    auto exact = cx::bounded_cast<FullSigned>(static_cast<Unsigned>(smax));
    auto preserved = cx::bounded_cast<Small>(11, Policy::preserve_range);
    return lo && lo->value() == -10 && hi && hi->value() == 10 &&
           !negative && negative.error().kind() == cx::ErrorCode::out_of_range &&
           !too_large && too_large.error().operation_id() == cx::CoreOperation::bounded_make &&
           clamped_lo && clamped_lo->value() == 0 &&
           clamped_hi && clamped_hi->value() == smax && exact && exact->value() == smax &&
           !preserved;
}

constexpr bool arithmetic_boundaries() {
    auto high = Small::make(9);
    auto low = Small::make(-9);
    if (!high || !low)
        return false;
    auto add = cx::bounded_add(*high, 2);
    auto keep = cx::bounded_add(*high, 2, Policy::preserve_range);
    auto sat = cx::bounded_add(*high, 2, Policy::saturate);
    auto sub = cx::bounded_sub(*low, 2, Policy::saturate);
    auto mul = cx::bounded_mul(*low, -2, Policy::saturate);
    auto div = cx::bounded_div(*low, 2);
    auto zero = cx::bounded_div(*low, 0, Policy::saturate);
    return !add && add.error().kind() == cx::ErrorCode::out_of_range &&
           keep && keep->value() == 9 && sat && sat->value() == 10 &&
           sub && sub->value() == -10 && mul && mul->value() == 10 &&
           div && div->value() == -4 && !zero &&
           zero.error().kind() == cx::ErrorCode::division_by_zero &&
           zero.error().operation_id() == cx::CoreOperation::try_div;
}

constexpr bool signed_limits() {
    constexpr auto min = std::numeric_limits<Signed>::min();
    constexpr auto max = std::numeric_limits<Signed>::max();
    auto lo = FullSigned::make(min);
    auto hi = FullSigned::make(max);
    if (!lo || !hi)
        return false;
    auto under = cx::bounded_add(*lo, Signed{-1});
    auto over = cx::bounded_sub(*hi, Signed{-1});
    auto sat_lo = cx::bounded_sub(*lo, Signed{1}, Policy::saturate);
    auto sat_hi = cx::bounded_div(*lo, Signed{-1}, Policy::saturate);
    auto product = cx::bounded_mul(*lo, Signed{-1});
    auto keep = cx::bounded_mul(*lo, Signed{-1}, Policy::preserve_range);
    auto negative_product = cx::bounded_mul(*hi, Signed{-2}, Policy::saturate);
    return !under && under.error().kind() == cx::ErrorCode::overflow &&
           !over && over.error().operation_id() == cx::CoreOperation::try_sub &&
           sat_lo && sat_lo->value() == min && sat_hi && sat_hi->value() == max &&
           !product && product.error().operation_id() == cx::CoreOperation::try_mul &&
           keep && keep->value() == min && negative_product && negative_product->value() == min;
}

constexpr bool unsigned_limits() {
    constexpr auto max = std::numeric_limits<Unsigned>::max();
    auto lo = FullUnsigned::make(Unsigned{0});
    auto hi = FullUnsigned::make(max);
    if (!lo || !hi)
        return false;
    auto under = cx::bounded_sub(*lo, Unsigned{1}, Policy::saturate);
    auto over = cx::bounded_add(*hi, Unsigned{1}, Policy::saturate);
    auto mul = cx::bounded_mul(*hi, Unsigned{2});
    auto keep = cx::bounded_sub(*lo, Unsigned{1}, Policy::preserve_range);
    return under && under->value() == 0 && over && over->value() == max &&
           !mul && mul.error().kind() == cx::ErrorCode::overflow && keep && keep->value() == 0;
}

constexpr bool shift_and_remainder_policies() {
    auto high=*Small::make(10), lower=*Small::make(-10);
    auto left=cx::bounded_shl(high,1,Policy::saturate);
    auto right=cx::bounded_shr(high,1);
    auto mod=cx::bounded_mod(lower,3);
    auto invalid=cx::bounded_shr(lower,0,Policy::preserve_range);
    auto zero=cx::bounded_mod(high,0,Policy::saturate);
    return left&&left->value()==10&&right&&right->value()==5
      &&mod&&mod->value()==-1
      &&!invalid&&invalid.error().operation_id()==cx::CoreOperation::try_shr
      &&!zero&&zero.error().kind()==cx::ErrorCode::division_by_zero;
}
static_assert(shift_and_remainder_policies());

template <class U>
concept accepts_add = requires(Small value, U rhs) { cx::bounded_add(value, rhs); };

static_assert(accepts_add<int>);
static_assert(!accepts_add<unsigned>);
static_assert(conversion_boundaries());
static_assert(arithmetic_boundaries());
static_assert(signed_limits());
static_assert(unsigned_limits());

} // namespace

int main() {
    assert(conversion_boundaries());
    assert(arithmetic_boundaries());
    assert(signed_limits());
    assert(unsigned_limits());
    assert(shift_and_remainder_policies());
}
