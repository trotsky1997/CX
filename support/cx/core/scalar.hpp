#pragma once
// SPDX-License-Identifier: Apache-2.0
// Freestanding subset. No allocator, exceptions or runtime dependency.
#include <concepts>
#include <cstddef>
#include <limits>
#include <type_traits>

namespace cx::core {
template<class T>
concept Integer = std::integral<T> && std::same_as<T, std::remove_cv_t<T>> &&
    !std::same_as<T,bool> && !std::same_as<T,char> && !std::same_as<T,wchar_t> &&
    !std::same_as<T,char8_t> && !std::same_as<T,char16_t> && !std::same_as<T,char32_t>;

template<Integer A, Integer B>
constexpr bool less(A a, B b) noexcept {
    if constexpr (std::is_signed_v<A> == std::is_signed_v<B>) return a < b;
    else if constexpr (std::is_signed_v<A>) return a < 0 || std::make_unsigned_t<A>(a) < b;
    else return b >= 0 && a < std::make_unsigned_t<B>(b);
}

template<Integer T, T Lo, T Hi, Integer U> requires (Lo <= Hi)
[[nodiscard]] constexpr bool fits(U x) noexcept {
    return !less(x, Lo) && !less(Hi, x);
}

[[nodiscard]] constexpr bool valid_slice(std::size_t size, std::size_t offset,
                                         std::size_t count) noexcept {
    return offset <= size && count <= size - offset;
}
} // namespace cx::core
