// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "integer_concept.hpp"
#include "result.hpp"
#include <limits>
#include <type_traits>

namespace cx {
namespace detail {
// The selected built-in integer types expose their true sign and digits.
// Compare only in a type that can represent the bound: never narrow a
// value before the range check, or compare a negative to an unsigned bound.
template<integer T,integer U>
constexpr bool integer_in_range(U value) noexcept {
    using To=std::numeric_limits<T>;
    using From=std::numeric_limits<U>;
    if constexpr (To::is_signed==From::is_signed) {
        if constexpr (To::digits>=From::digits) return true;
        else return value>=static_cast<U>(To::min()) && value<=static_cast<U>(To::max());
    } else if constexpr (From::is_signed) {
        if (value<0) return false;
        if constexpr (To::digits>=From::digits) return true;
        else return value<=static_cast<U>(To::max());
    } else {
        if constexpr (To::digits>=From::digits) return true;
        else return value<=static_cast<U>(To::max());
    }
}
} // namespace detail

template <integer T, class... Explicit, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_cast(U x) noexcept {
    if (!detail::integer_in_range<T>(x))
        return std::unexpected(Error::out_of_range(CoreOperation::try_cast));
    return static_cast<T>(x);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_mul(T a, U b) noexcept {
    using Limits = std::numeric_limits<T>;
    if (a == 0 || b == 0)
        return T{0};
    if constexpr (!Limits::is_signed) {
        if (a > Limits::max() / b)
            return std::unexpected(Error::overflow(CoreOperation::try_mul));
    } else if (a > 0) {
        if ((b > 0 && a > Limits::max() / b) || (b < 0 && b < Limits::min() / a))
            return std::unexpected(Error::overflow(CoreOperation::try_mul));
    } else {
        if ((b > 0 && a < Limits::min() / b) || (b < 0 && a < Limits::max() / b))
            return std::unexpected(Error::overflow(CoreOperation::try_mul));
    }
    return static_cast<T>(a * b);
}

} // namespace cx
