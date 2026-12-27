// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <compare>

namespace cx::detail {
template<class T>
constexpr std::strong_ordering bounded_order(T value,T other) noexcept {
    if (value < other)
        return std::strong_ordering::less;
    if (value > other)
        return std::strong_ordering::greater;
    return std::strong_ordering::equal;
}
} // namespace cx::detail
