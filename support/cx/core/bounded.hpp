#pragma once
// SPDX-License-Identifier: Apache-2.0
#if __has_include(<cx/safety.hpp>)
#include <cx/safety.hpp>
#else
#include "../safety.hpp"
#endif
#include "result.hpp"

#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>

namespace cx {

template <integer T, T Lo, T Hi>
    requires(std::same_as<T, std::remove_cv_t<T>> && Lo <= Hi)
class Bounded {
    T value_;

    constexpr explicit Bounded(T v) noexcept : value_(v) {}

  public:
    using value_type = T;
    static constexpr T lower = Lo;
    static constexpr T upper = Hi;

    Bounded() = delete;
    constexpr Bounded(const Bounded &) noexcept = default;
    constexpr Bounded(Bounded &&) noexcept = default;
    constexpr Bounded &operator=(const Bounded &) noexcept = default;
    constexpr Bounded &operator=(Bounded &&) noexcept = default;
    constexpr ~Bounded() noexcept = default;

    template <class... Explicit, integer U>
        requires(sizeof...(Explicit) == 0)
    [[nodiscard]] static constexpr Result<Bounded> make(U x) noexcept {
        if (std::cmp_less(x, Lo) || std::cmp_greater(x, Hi))
            return std::unexpected(Error::out_of_range(CoreOperation::bounded_make));
        return Bounded(static_cast<T>(x));
    }

    [[nodiscard]] constexpr T value() const noexcept { return value_; }

    constexpr bool operator==(const Bounded &) const noexcept = default;
    constexpr std::strong_ordering operator<=>(const Bounded &other) const noexcept {
        if (value_ < other.value_)
            return std::strong_ordering::less;
        if (value_ > other.value_)
            return std::strong_ordering::greater;
        return std::strong_ordering::equal;
    }
};

namespace detail {

template <class T> inline constexpr bool is_bounded_v = false;

template <integer T, T Lo, T Hi>
inline constexpr bool is_bounded_v<Bounded<T, Lo, Hi>> = true;

template <class T> inline constexpr bool is_cx_span_v = false;

template <class T, std::size_t Extent>
inline constexpr bool is_cx_span_v<cx::span<T, Extent>> = true;

template <class X>
concept index_value = integer<X> || is_bounded_v<std::remove_cvref_t<X>>;

template <integer U> [[nodiscard]] constexpr U unwrap_index(U x) noexcept { return x; }

template <integer T, T Lo, T Hi>
[[nodiscard]] constexpr T unwrap_index(Bounded<T, Lo, Hi> x) noexcept {
    return x.value();
}

// Test the complete source integer before converting it to a container offset.
// This also handles a Bounded index whose proof interval is wider than the
// current number of active elements.
template <index_value Index>
[[nodiscard]] constexpr bool index_in_range(Index index, std::size_t extent) noexcept {
    const auto raw = unwrap_index(index);
    return std::cmp_greater_equal(raw, 0) && std::cmp_less(raw, extent);
}

template <class Range>
concept borrowable_range =
    std::ranges::borrowed_range<Range> || is_cx_span_v<std::remove_cvref_t<Range>>;

inline constexpr std::unexpected<Error> try_at_out_of_range{
    Error::out_of_range(CoreOperation::try_at)};
inline constexpr std::unexpected<Error> slice_out_of_range{
    Error::out_of_range(CoreOperation::slice)};

} // namespace detail

template <integer T, class... Explicit, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_cast(U x) noexcept {
    if (!std::in_range<T>(x))
        return std::unexpected(Error::out_of_range(CoreOperation::try_cast));
    return static_cast<T>(x);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_add(T a, U b) noexcept {
    using Limits = std::numeric_limits<T>;
    if constexpr (std::is_signed_v<T>) {
        if ((b > 0 && a > Limits::max() - b) || (b < 0 && a < Limits::min() - b))
            return std::unexpected(Error::overflow(CoreOperation::try_add));
    } else {
        if (a > Limits::max() - b)
            return std::unexpected(Error::overflow(CoreOperation::try_add));
    }
    return static_cast<T>(a + b);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_sub(T a, U b) noexcept {
    using Limits = std::numeric_limits<T>;
    if constexpr (std::is_signed_v<T>) {
        if ((b > 0 && a < Limits::min() + b) || (b < 0 && a > Limits::max() + b))
            return std::unexpected(Error::overflow(CoreOperation::try_sub));
    } else {
        if (a < b)
            return std::unexpected(Error::overflow(CoreOperation::try_sub));
    }
    return static_cast<T>(a - b);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_mul(T a, U b) noexcept {
    using Limits = std::numeric_limits<T>;
    if (a == 0 || b == 0)
        return T{0};
    if constexpr (std::is_unsigned_v<T>) {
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

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_div(T a, U b) noexcept {
    if (b == 0)
        return std::unexpected(Error::division_by_zero(CoreOperation::try_div));
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T{-1})
            return std::unexpected(Error::overflow(CoreOperation::try_div));
    }
    return static_cast<T>(a / b);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, U> &&
             std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_mod(T a, U b) noexcept {
    if (b == 0)
        return std::unexpected(Error::division_by_zero(CoreOperation::try_mod));
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T{-1})
            return std::unexpected(Error::overflow(CoreOperation::try_mod));
    }
    return static_cast<T>(a % b);
}

template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_shl(T x, U shift) noexcept {
    using Unsigned = std::make_unsigned_t<T>;
    constexpr int width = std::numeric_limits<Unsigned>::digits;
    if (std::cmp_less(shift, 0) || std::cmp_greater_equal(shift, width))
        return std::unexpected(Error::invalid_shift(CoreOperation::try_shl));
    if constexpr (std::is_signed_v<T>) {
        if (x < 0)
            return std::unexpected(Error::invalid_shift(CoreOperation::try_shl));
    }
    const auto count = static_cast<unsigned>(shift);
    constexpr T max_val = std::numeric_limits<T>::max();
    if (x > static_cast<T>(max_val >> count))
        return std::unexpected(Error::overflow(CoreOperation::try_shl));
    return static_cast<T>(static_cast<Unsigned>(x) << count);
}

// Right shifts operate on a nonnegative value, with the same width policy as
// try_shl. Unlike a built-in promoted shift this uses the declared T width.
template <class... Explicit, integer T, integer U>
    requires(sizeof...(Explicit) == 0 && std::same_as<T, std::remove_cv_t<T>>)
[[nodiscard]] constexpr Result<T> try_shr(T x, U shift) noexcept {
    using Unsigned = std::make_unsigned_t<T>;
    constexpr int width = std::numeric_limits<Unsigned>::digits;
    if (std::cmp_less(shift, 0) || std::cmp_greater_equal(shift, width))
        return std::unexpected(Error::invalid_shift(CoreOperation::try_shr));
    if constexpr (std::is_signed_v<T>) {
        if (x < 0)
            return std::unexpected(Error::invalid_shift(CoreOperation::try_shr));
    }
    return static_cast<T>(static_cast<Unsigned>(x) >> static_cast<unsigned>(shift));
}

// Static checked indexing: requires 0 <= Lo <= Hi < N at compile time.
template <class Element, std::size_t N, integer T, T Lo, T Hi>
    requires(N > 0 && std::cmp_greater_equal(Lo, 0) && std::cmp_less(Hi, N))
[[nodiscard]] constexpr Element &at(Element (&arr)[N], Bounded<T, Lo, Hi> index) noexcept {
    return arr[static_cast<std::size_t>(index.value())];
}

template <class Element, std::size_t N, integer T, T Lo, T Hi>
void at(Element (&&)[N], Bounded<T, Lo, Hi>) = delete;

template <class Element, std::size_t N, integer T, T Lo, T Hi>
    requires(N > 0 && std::cmp_greater_equal(Lo, 0) && std::cmp_less(Hi, N))
[[nodiscard]] constexpr Element &at(std::array<Element, N> &arr,
                                    Bounded<T, Lo, Hi> index) noexcept {
    return arr[static_cast<std::size_t>(index.value())];
}

template <class Element, std::size_t N, integer T, T Lo, T Hi>
    requires(N > 0 && std::cmp_greater_equal(Lo, 0) && std::cmp_less(Hi, N))
[[nodiscard]] constexpr const Element &at(const std::array<Element, N> &arr,
                                          Bounded<T, Lo, Hi> index) noexcept {
    return arr[static_cast<std::size_t>(index.value())];
}

template <class Element, std::size_t N, integer T, T Lo, T Hi>
void at(std::array<Element, N> &&, Bounded<T, Lo, Hi>) = delete;

template <class Element, std::size_t N, integer T, T Lo, T Hi>
void at(const std::array<Element, N> &&, Bounded<T, Lo, Hi>) = delete;

template <class Element, std::size_t N, integer T, T Lo, T Hi>
    requires(N != std::dynamic_extent && N > 0 && std::cmp_greater_equal(Lo, 0) &&
             std::cmp_less(Hi, N))
[[nodiscard]] constexpr Element &at(std::span<Element, N> view,
                                    Bounded<T, Lo, Hi> index) noexcept {
    return view[static_cast<std::size_t>(index.value())];
}

template <class Element, std::size_t N, integer T, T Lo, T Hi>
    requires(N != std::dynamic_extent && N > 0 && std::cmp_greater_equal(Lo, 0) &&
             std::cmp_less(Hi, N))
[[nodiscard]] constexpr Element &at(cx::span<Element, N> view,
                                    Bounded<T, Lo, Hi> index) noexcept {
    return view.at(static_cast<std::size_t>(index.value()));
}

// Dynamic checked indexing: always re-validates against current runtime size,
// preserves element constness, rejects proxy references and rvalue owning ranges.
template <class... Explicit, class Range, detail::index_value Index>
    requires(sizeof...(Explicit) == 0 && std::ranges::random_access_range<Range> &&
             std::ranges::sized_range<Range> && detail::borrowable_range<Range> &&
             std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>)
[[nodiscard]] constexpr Result<
    std::reference_wrapper<std::remove_reference_t<std::ranges::range_reference_t<Range>>>>
try_at(Range &&range, Index index) noexcept(
    noexcept(std::ranges::size(range)) &&
    noexcept(std::ranges::iterator_t<Range>(std::ranges::begin(range))) &&
    std::is_nothrow_destructible_v<std::ranges::iterator_t<Range>> &&
    noexcept(std::declval<std::ranges::iterator_t<Range> &>()[std::ranges::range_difference_t<Range>{0}])) {
    using Diff = std::ranges::range_difference_t<Range>;
    const auto size = std::ranges::size(range);
    const auto raw = detail::unwrap_index(index);
    if (std::cmp_less(raw, 0) || std::cmp_greater_equal(raw, size) ||
        std::cmp_greater(raw, std::numeric_limits<Diff>::max()))
        return detail::try_at_out_of_range;
    auto it = std::ranges::begin(range);
    return std::ref(it[static_cast<Diff>(raw)]);
}

// Checked contiguous slicing: verifies 0 <= offset <= size and 0 <= count <= size - offset
// without adding offset + count; allows empty tail slices; preserves const and rejects
// rvalue owning containers.
template <class... Explicit, class Range, detail::index_value Offset, detail::index_value Count>
    requires(sizeof...(Explicit) == 0 && std::ranges::contiguous_range<Range> &&
             std::ranges::sized_range<Range> && detail::borrowable_range<Range> &&
             std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>)
[[nodiscard]] constexpr Result<
    std::span<std::remove_reference_t<std::ranges::range_reference_t<Range>>>>
slice(Range &&range, Offset offset,
      Count count) noexcept(noexcept(std::ranges::size(range)) &&
                            noexcept(std::ranges::data(range))) {
    using Element = std::remove_reference_t<std::ranges::range_reference_t<Range>>;
    const std::size_t size = static_cast<std::size_t>(std::ranges::size(range));
    const auto raw_off = detail::unwrap_index(offset);
    const auto raw_cnt = detail::unwrap_index(count);
    if (std::cmp_less(raw_off, 0) || std::cmp_greater(raw_off, size))
        return detail::slice_out_of_range;
    const std::size_t off = static_cast<std::size_t>(raw_off);
    const std::size_t remaining = size - off;
    if (std::cmp_less(raw_cnt, 0) || std::cmp_greater(raw_cnt, remaining))
        return detail::slice_out_of_range;
    const std::size_t cnt = static_cast<std::size_t>(raw_cnt);
    return std::span<Element>(std::ranges::data(range), size).subspan(off, cnt);
}

} // namespace cx
