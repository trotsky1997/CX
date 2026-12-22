#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <concepts>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

namespace cx {
[[noreturn]] inline void trap() noexcept { std::abort(); }

template <class T>
concept integer =
    std::integral<T> && !std::same_as<std::remove_cv_t<T>, bool> &&
    !std::same_as<std::remove_cv_t<T>, char> && !std::same_as<std::remove_cv_t<T>, wchar_t> &&
    !std::same_as<std::remove_cv_t<T>, char8_t> && !std::same_as<std::remove_cv_t<T>, char16_t> &&
    !std::same_as<std::remove_cv_t<T>, char32_t>;

template <integer T, integer U> constexpr T checked_cast(U value) noexcept {
    if (!std::in_range<T>(value))
        trap();
    return static_cast<T>(value);
}
template <integer T, integer U> constexpr T saturating_cast(U value) noexcept {
    using Limits = std::numeric_limits<T>;
    if (std::cmp_less(value, Limits::min()))
        return Limits::min();
    if (std::cmp_greater(value, Limits::max()))
        return Limits::max();
    return static_cast<T>(value);
}
template <integer T, integer U> constexpr T truncating_cast(U value) noexcept {
    return static_cast<T>(value);
}
template <integer T> constexpr bool add_overflows(T a, T b) noexcept {
    using Limits = std::numeric_limits<T>;
    if constexpr (std::is_signed_v<T>)
        if (b < 0)
            return a < Limits::min() - b;
    return a > Limits::max() - b;
}
template <integer T> constexpr T checked_add(T a, T b) noexcept {
    if (add_overflows(a, b))
        trap();
    return static_cast<T>(a + b);
}
template <integer T> constexpr T saturating_add(T a, T b) noexcept {
    if (!add_overflows(a, b))
        return static_cast<T>(a + b);
    return b < 0 ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
}
template <integer T> constexpr T wrapping_add(T a, T b) noexcept {
    using U = std::make_unsigned_t<T>;
    using W = std::make_unsigned_t<decltype(+U{})>;
    return static_cast<T>(static_cast<W>(a) + static_cast<W>(b));
}
template <integer T> constexpr T checked_sub(T a, T b) noexcept {
    using Limits = std::numeric_limits<T>;
    if ((b > 0 && a < Limits::min() + b) || (b < 0 && a > Limits::max() + b))
        trap();
    return static_cast<T>(a - b);
}
template <integer T> constexpr T checked_mul(T a, T b) noexcept {
    using Limits = std::numeric_limits<T>;
    if (a == 0 || b == 0)
        return 0;
    if constexpr (std::is_unsigned_v<T>) {
        if (a > Limits::max() / b)
            trap();
    } else if (a > 0) {
        if ((b > 0 && a > Limits::max() / b) || (b < 0 && b < Limits::min() / a))
            trap();
    } else if ((b > 0 && a < Limits::min() / b) || (b < 0 && a < Limits::max() / b))
        trap();
    return static_cast<T>(a * b);
}
template <integer T> constexpr T checked_div(T a, T b) noexcept {
    if (!b)
        trap();
    if constexpr (std::is_signed_v<T>)
        if (b == -1 && a == std::numeric_limits<T>::min())
            trap();
    return static_cast<T>(a / b);
}
template <integer T> constexpr T checked_mod(T a, T b) noexcept {
    if (!b)
        trap();
    if constexpr (std::is_signed_v<T>)
        if (b == -1 && a == std::numeric_limits<T>::min())
            trap();
    return static_cast<T>(a % b);
}
template <integer T, integer U> constexpr T checked_shl(T x, U bits) noexcept {
    if (std::cmp_less(bits, 0) ||
        std::cmp_greater_equal(bits, std::numeric_limits<std::make_unsigned_t<T>>::digits))
        trap();
    return static_cast<T>(x << bits);
}

template <class T> class optional_ref {
    T *p_ = nullptr;

  public:
    constexpr optional_ref() noexcept = default;
    constexpr explicit optional_ref(T &obj) noexcept : p_(std::addressof(obj)) {}
    optional_ref(T &&) = delete;
    constexpr explicit operator bool() const noexcept { return p_ != nullptr; }
    constexpr bool has_value() const noexcept { return p_ != nullptr; }
    constexpr T &value() const noexcept {
        if (!p_)
            trap();
        return *p_;
    }
    constexpr T &operator*() const noexcept { return value(); }
    constexpr T *operator->() const noexcept { return std::addressof(value()); }
    constexpr void reset() noexcept { p_ = nullptr; }
};

template <class T, std::size_t Extent = std::dynamic_extent> class span {
    std::span<T, Extent> view_;

  public:
    constexpr span()
        requires(Extent == 0 || Extent == std::dynamic_extent)
    = default;
    template <class Range>
        requires std::constructible_from<std::span<T, Extent>, Range &>
    constexpr explicit span(Range &range) : view_(make_view(range)) {}
    constexpr std::size_t size() const noexcept { return view_.size(); }
    constexpr bool empty() const noexcept { return view_.empty(); }
    constexpr T &at(std::size_t i) const noexcept {
        if (i >= size())
            trap();
        return view_[i];
    }
    constexpr T &operator[](std::size_t i) const noexcept { return at(i); }
    constexpr T &front() const noexcept { return at(0); }
    constexpr T &back() const noexcept {
        if (empty())
            trap();
        return at(size() - 1);
    }
    constexpr auto begin() const noexcept { return view_.begin(); }
    constexpr auto end() const noexcept { return view_.end(); }

  private:
    template <class Range> static constexpr std::span<T, Extent> make_view(Range &r) {
        if constexpr (Extent != std::dynamic_extent)
            if (std::size(r) != Extent)
                trap();
        return std::span<T, Extent>(r);
    }
};
template <class T, std::size_t N> span(T (&)[N]) -> span<T, N>;
} // namespace cx
