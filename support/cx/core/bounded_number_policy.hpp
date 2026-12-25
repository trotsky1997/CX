#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "bounded.hpp"

#include <concepts>
#include <type_traits>
#include <utility>

namespace cx {

// preserve_range keeps the original value when arithmetic exceeds the bounds.
// saturate selects the nearest bound. report_errors returns the checked error.
// Conversion has no original value, so preserve_range reports invalid inputs.
enum class BoundedNumberPolicy { preserve_range, saturate, report_errors };

template <class B>
concept bounded_number = detail::is_bounded_v<std::remove_cvref_t<B>>;

// B must be a Bounded specialization. The input is compared before conversion.
template <bounded_number B, integer U>
    requires std::same_as<B, std::remove_cvref_t<B>>
[[nodiscard]] constexpr Result<B> bounded_cast(
    U value, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    if (policy == BoundedNumberPolicy::saturate) {
        if (std::cmp_less(value, B::lower))
            return B::make(B::lower);
        if (std::cmp_greater(value, B::upper))
            return B::make(B::upper);
    }
    return B::make(value);
}

namespace detail {

// An arithmetic failure may occur before a representable value can be checked
// against the narrower bounds. Direction is determined from the operands.
template <bounded_number B>
[[nodiscard]] constexpr Result<B> bounded_arithmetic_result(
    B original, Result<typename B::value_type> result, bool below,
    BoundedNumberPolicy policy) noexcept {
    if (!result) {
        if (result.error().kind() != ErrorCode::overflow)
            return std::unexpected(result.error());
        if (policy == BoundedNumberPolicy::preserve_range)
            return original;
        if (policy == BoundedNumberPolicy::saturate)
            return B::make(below ? B::lower : B::upper);
        return std::unexpected(result.error());
    }
    auto checked = B::make(*result);
    if (checked)
        return checked;
    if (policy == BoundedNumberPolicy::preserve_range)
        return original;
    if (policy == BoundedNumberPolicy::saturate)
        return B::make(std::cmp_less(*result, B::lower) ? B::lower : B::upper);
    return std::unexpected(checked.error());
}

} // namespace detail

// Operands must have the same underlying integer type. Convert explicitly with
// try_cast or bounded_cast when working with a different integer type.
template <bounded_number B, integer U>
    requires std::same_as<U, typename B::value_type>
[[nodiscard]] constexpr Result<B> bounded_add(
    B value, U rhs, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    bool below = false;
    if constexpr (std::is_signed_v<U>)
        below = rhs < 0;
    return detail::bounded_arithmetic_result(value, try_add(value.value(), rhs), below, policy);
}

template <bounded_number B, integer U>
    requires std::same_as<U, typename B::value_type>
[[nodiscard]] constexpr Result<B> bounded_sub(
    B value, U rhs, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    bool below = true;
    if constexpr (std::is_signed_v<U>)
        below = rhs > 0;
    return detail::bounded_arithmetic_result(value, try_sub(value.value(), rhs), below, policy);
}

template <bounded_number B, integer U>
    requires std::same_as<U, typename B::value_type>
[[nodiscard]] constexpr Result<B> bounded_mul(
    B value, U rhs, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    bool below = false;
    if constexpr (std::is_signed_v<U>)
        below = (value.value() < 0) != (rhs < 0);
    return detail::bounded_arithmetic_result(value, try_mul(value.value(), rhs), below, policy);
}

template <bounded_number B, integer U>
    requires std::same_as<U, typename B::value_type>
[[nodiscard]] constexpr Result<B> bounded_div(
    B value, U rhs, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    bool below = false;
    if constexpr (std::is_signed_v<U>)
        below = (value.value() < 0) != (rhs < 0);
    return detail::bounded_arithmetic_result(value, try_div(value.value(), rhs), below, policy);
}

// Remainder is defined only when the quotient is representable. A failed
// quotient (division by zero or min / -1) is never masked by a range policy.
template <bounded_number B, integer U>
    requires std::same_as<U, typename B::value_type>
[[nodiscard]] constexpr Result<B> bounded_mod(
    B value, U rhs, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    auto result = try_mod(value.value(), rhs);
    if (!result)
        return std::unexpected(result.error());
    return detail::bounded_arithmetic_result(value, result, false, policy);
}

// A shift count may have any integer type. Invalid count or negative signed
// operand is a contract error, not a range event. An overflowing left shift
// is always above the upper bound; a valid right shift cannot overflow T.
template <bounded_number B, integer U>
[[nodiscard]] constexpr Result<B> bounded_shl(
    B value, U shift, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    return detail::bounded_arithmetic_result(value, try_shl(value.value(), shift), false, policy);
}

template <bounded_number B, integer U>
[[nodiscard]] constexpr Result<B> bounded_shr(
    B value, U shift, BoundedNumberPolicy policy = BoundedNumberPolicy::report_errors) noexcept {
    return detail::bounded_arithmetic_result(value, try_shr(value.value(), shift), true, policy);
}

} // namespace cx
