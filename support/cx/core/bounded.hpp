#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar.hpp"
#include <expected>
#include <span>
#include <string_view>

namespace cx::core {
enum class Errc {
    range, overflow, expired, exhausted, invalid_path, invalid_utf8, io, limit,
    cancelled, timeout, closed, same_file, failed, invalid_state
};
struct Error {
    Errc kind;
    int native = 0;
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind) {
        case Errc::range: return "cx.core.out_of_range";
        case Errc::overflow: return "cx.core.overflow";
        case Errc::expired: return "cx.core.expired";
        case Errc::exhausted: return "cx.core.exhausted";
        case Errc::invalid_path: return "cx.core.invalid_path";
        case Errc::invalid_utf8: return "cx.core.invalid_utf8";
        case Errc::io: return "cx.core.io";
        case Errc::limit: return "cx.core.limit";
        case Errc::cancelled: return "cx.core.cancelled";
        case Errc::timeout: return "cx.core.timeout";
        case Errc::closed: return "cx.core.closed";
        case Errc::same_file: return "cx.core.same_file";
        case Errc::failed: return "cx.core.failed";
        case Errc::invalid_state: return "cx.core.invalid_state";
        }
        return "cx.core.unknown";
    }
    constexpr bool operator==(const Error&) const = default;
};
template<class T> using Result = std::expected<T, Error>;

template<Integer T, T Lo, T Hi> requires (Lo <= Hi)
class Bounded {
    T value_;
    constexpr explicit Bounded(T x) noexcept : value_(x) {}
public:
    using value_type = T;
    static constexpr T minimum = Lo, maximum = Hi;
    template<Integer U>
    [[nodiscard]] static constexpr Result<Bounded> make(U x) noexcept {
        if (!fits<T, Lo, Hi>(x)) return std::unexpected<Error>(Error{Errc::range});
        return Bounded(static_cast<T>(x));
    }
    [[nodiscard]] constexpr T value() const noexcept { return value_; }
    constexpr bool operator==(const Bounded&) const = default;
};

template<Integer T>
[[nodiscard]] constexpr Result<T> try_add(T a, T b) noexcept {
    using L = std::numeric_limits<T>;
    if ((b > 0 && a > L::max() - b) || (b < 0 && a < L::min() - b))
        return std::unexpected<Error>(Error{Errc::overflow});
    return static_cast<T>(a + b);
}
template<Integer T>
[[nodiscard]] constexpr Result<T> try_sub(T a, T b) noexcept {
    using L = std::numeric_limits<T>;
    if ((b > 0 && a < L::min() + b) || (b < 0 && a > L::max() + b))
        return std::unexpected<Error>(Error{Errc::overflow});
    return static_cast<T>(a - b);
}
template<Integer T>
[[nodiscard]] constexpr Result<T> try_mul(T a, T b) noexcept {
    using L = std::numeric_limits<T>;
    if (a == 0 || b == 0) return T{0};
    bool overflow = a > 0 ? (b > 0 ? a > L::max()/b : b < L::min()/a)
                          : (b > 0 ? a < L::min()/b : a < L::max()/b);
    if (overflow) return std::unexpected<Error>(Error{Errc::overflow});
    return static_cast<T>(a * b);
}
// The first argument carries the storage, even though the view itself is
// passed by value and returned inside expected. Tell CXC about this edge at
// the declaration so it also survives an SDK/system-header boundary.
template<class T, std::size_t N>
#if __has_cpp_attribute(cx::returns_borrowed_from)
[[cx::returns_borrowed_from(1)]]
#endif
[[nodiscard]] constexpr Result<std::span<T>> slice(std::span<T,N> data,
        std::size_t offset, std::size_t count) noexcept {
    if (!valid_slice(data.size(), offset, count)) return std::unexpected<Error>(Error{Errc::range});
    return data.subspan(offset, count);
}
template<class T, std::size_t N, Integer U, U Lo, U Hi>
#if __has_cpp_attribute(cx::returns_borrowed_from)
[[cx::returns_borrowed_from(1)]]
#endif
[[nodiscard]] constexpr Result<std::span<T,1>> at(std::span<T,N> data,
                                                   Bounded<U,Lo,Hi> index) noexcept {
    // A trivially copyable wrapper can be forged with bit_cast. Validate
    // at the use site even for static extents. Inlining can remove redundancy.
    if (!fits<U, Lo, Hi>(index.value()) || less(index.value(), 0) ||
        !less(index.value(), data.size()))
        return std::unexpected<Error>(Error{Errc::range});
    return std::span<T,1>(data.data() + index.value(), 1);
}
} // namespace cx::core
namespace cx { template<core::Integer T, T Lo, T Hi> using Bounded = core::Bounded<T, Lo, Hi>; }
