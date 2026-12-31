#pragma once
#include <array>
#include <cstdint>
#include <source_location>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx {
// Fixed storage works in constant evaluation and at runtime. No references to
// temporary user data survive the call, including names constructed in a loop.
enum class step_kind { boolean, signed_integer, unsigned_integer, floating };
struct trace_step {
    std::array<char, 96> name{};
    std::size_t length = 0;
    std::source_location site;
    step_kind kind{};
    std::int64_t signed_value = 0;
    std::uint64_t unsigned_value = 0;
    double floating_value = 0;
    bool in_constant_evaluation = false;
};
template <class T, std::size_t N> struct observation;
template <std::size_t N = 64> struct trace {
    static_assert(N > 0 && N <= 4096);
    std::array<trace_step, N> steps{};
    std::size_t size = 0;
    std::size_t dropped = 0;
    template <class T>
        requires((std::is_arithmetic_v<T> || std::is_enum_v<T>) && sizeof(T) <= 8)
    constexpr T record(std::string_view label, T value,
                       std::source_location site = std::source_location::current()) {
        if (size == N || label.size() > steps.front().name.size()) {
            ++dropped;
            return value;
        }
        auto &s = steps[size++];
        s.site = site;
        s.length = label.size();
        for (std::size_t i = 0; i < s.length; ++i)
            s.name[i] = label[i];
#if __cplusplus >= 202302L
        if consteval {
            s.in_constant_evaluation = true;
        } else {
            s.in_constant_evaluation = false;
        }
#else
        s.in_constant_evaluation = std::is_constant_evaluated();
#endif
        if constexpr (std::is_floating_point_v<T>) {
            s.kind = step_kind::floating;
            s.floating_value = static_cast<double>(value);
        } else if constexpr (std::is_same_v<T, bool>) {
            s.kind = step_kind::boolean;
            s.unsigned_value = value;
        } else if constexpr (std::is_signed_v<T> || [] {
                                 if constexpr (std::is_enum_v<T>)
                                     return std::is_signed_v<std::underlying_type_t<T>>;
                                 return false;
                             }()) {
            s.kind = step_kind::signed_integer;
            s.signed_value = static_cast<std::int64_t>(value);
        } else {
            s.kind = step_kind::unsigned_integer;
            s.unsigned_value = static_cast<std::uint64_t>(value);
        }
        return value;
    }
    template <class T> constexpr auto finish(T value) const {
        return observation<T, N>{std::move(value), *this};
    }
};
template <class T, std::size_t N> struct observation {
    T cx_result;
    trace<N> cx_steps;
};
} // namespace cx
