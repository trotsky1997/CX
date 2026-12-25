// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/unit.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::test {

// A match result owns its explanation so it remains valid after the matcher
// and the values used to produce it have gone out of scope.
struct MatchResult {
    bool matched = false;
    std::string detail;
    explicit operator bool() const noexcept { return matched; }
};

namespace matcher_detail {
template<class T>
std::string describe(const T& value) {
    using Value = std::remove_cvref_t<T>;
    if constexpr (std::same_as<Value, std::string>) {
        return "\"" + value + "\"";
    } else if constexpr (std::same_as<Value, std::string_view>) {
        return "\"" + std::string(value) + "\"";
    } else if constexpr (std::same_as<Value, const char*> || std::same_as<Value, char*>) {
        return value ? "\"" + std::string(value) + "\"" : "<null string>";
    } else if constexpr (std::same_as<Value, bool>) {
        return value ? "true" : "false";
    } else if constexpr (std::integral<Value>) {
        if constexpr (std::is_signed_v<Value>) return std::to_string(static_cast<long long>(value));
        else return std::to_string(static_cast<unsigned long long>(value));
    } else if constexpr (std::floating_point<Value>) {
        return std::to_string(static_cast<long double>(value));
    } else if constexpr (std::is_enum_v<Value>) {
        return std::to_string(static_cast<std::underlying_type_t<Value>>(value));
    } else {
        return "<value unavailable>";
    }
}

template<class T> struct is_initializer_list : std::false_type {};
template<class T> struct is_initializer_list<std::initializer_list<T>> : std::true_type {};

template<class Range>
auto expected_range(Range&& expected) {
    using Value = std::decay_t<Range>;
    if constexpr (is_initializer_list<Value>::value) {
        // initializer_list copies only a view of its backing array.
        // Own the values for a matcher that may outlive the expression.
        return std::vector<typename Value::value_type>(expected.begin(),expected.end());
    } else {
        return Value(std::forward<Range>(expected));
    }
}

} // namespace matcher_detail

// Factories return ordinary value objects and can be moved into or captured by
// other callables. Matchers are invoked with (const actual value).
template<class Expected>
auto equal_to(Expected&& expected) {
    using Value = std::decay_t<Expected>;
    return [wanted = Value(std::forward<Expected>(expected))](const auto& actual) -> MatchResult {
        if constexpr (requires { { actual == wanted } -> std::convertible_to<bool>; }) {
            const bool matched = static_cast<bool>(actual == wanted);
            if (matched) return {true, {}};
            return {false, "expected " + matcher_detail::describe(wanted) + ", got " +
                              matcher_detail::describe(actual)};
        } else {
            return {false, "actual value cannot be compared with expected " +
                              matcher_detail::describe(wanted)};
        }
    };
}

// Compare once and own a useful expected/actual explanation on failure.
template<class Expected>
auto less_than(Expected&& upper_bound) {
    return [upper=std::decay_t<Expected>(std::forward<Expected>(upper_bound))](const auto& actual) -> MatchResult {
        if constexpr (requires { { actual < upper } -> std::convertible_to<bool>; }) {
            if (actual < upper) return {true,{}};
            return {false,"expected less than "+matcher_detail::describe(upper)+", got "+matcher_detail::describe(actual)};
        } else {
            return {false,"values cannot be ordered"};
        }
    };
}

// Evaluate exactly once. Skip and fatal assertion unwind the current fixture;
// neither is an application exception, even when the expected type is broad.
template<class Exception>
auto throws_as() {
    return [](auto&& callable) -> MatchResult {
        try { std::invoke(std::forward<decltype(callable)>(callable)); }
        catch (const detail::AbortTest&) { throw; }
        catch (const detail::SkipTest&) { throw; }
        catch (const Exception&) { return {true,{}}; }
        catch (...) { return {false,"callable threw a different exception type"}; }
        return {false,"callable returned without throwing"};
    };
}

template<std::floating_point Number>
auto near(Number expected, Number tolerance) {
    return [expected, tolerance](const auto& actual) -> MatchResult {
        using Actual = std::remove_cvref_t<decltype(actual)>;
        if constexpr (!std::is_arithmetic_v<Actual>) {
            return {false, "near matcher requires an arithmetic actual value"};
        } else {
            const long double got = static_cast<long double>(actual);
            const long double wanted = static_cast<long double>(expected);
            const long double allowed = static_cast<long double>(tolerance);
            if (!(allowed >= 0) || !std::isfinite(allowed))
                return {false, "tolerance must be finite and non-negative"};
            const long double difference = std::fabs(got - wanted);
            if (std::isfinite(got) && std::isfinite(wanted) && difference <= allowed)
                return {true, {}};
            return {false, "expected " + matcher_detail::describe(expected) + " +/- " +
                              matcher_detail::describe(tolerance) + ", got " +
                              matcher_detail::describe(actual) + " (difference " +
                              std::to_string(difference) + ")"};
        }
    };
}

template<class Expected, class Absolute, class Relative>
    requires (std::is_arithmetic_v<Expected> && std::is_arithmetic_v<Absolute> &&
              std::is_arithmetic_v<Relative>)
auto near_relative(Expected expected, Absolute absolute_tolerance, Relative relative_tolerance) {
    return [expected, absolute_tolerance, relative_tolerance](const auto& actual) -> MatchResult {
        using Actual = std::remove_cvref_t<decltype(actual)>;
        if constexpr (!std::is_arithmetic_v<Actual>) {
            return {false, "near_relative matcher requires an arithmetic actual value"};
        } else {
            const long double got = static_cast<long double>(actual);
            const long double wanted = static_cast<long double>(expected);
            const long double absolute = static_cast<long double>(absolute_tolerance);
            const long double relative = static_cast<long double>(relative_tolerance);
            if (!std::isfinite(absolute) || !std::isfinite(relative) || absolute < 0 || relative < 0)
                return {false, "absolute and relative tolerances must be finite and non-negative"};
            if (!std::isfinite(got) || !std::isfinite(wanted))
                return {false, "expected and actual values must be finite"};
            const long double difference = std::fabs(got - wanted);
            const long double scale = std::max(std::fabs(got), std::fabs(wanted));
            const long double allowed = absolute + relative * scale;
            // Rescale if intermediate arithmetic overflows.
            const bool matched = std::isfinite(difference) && std::isfinite(allowed)
                ? difference <= allowed
                : std::fabs(got / scale - wanted / scale) <= absolute / scale + relative;
            if (matched) return {true, {}};
            return {false, "expected " + matcher_detail::describe(expected) + ", got " +
                              matcher_detail::describe(actual) + " (absolute tolerance " +
                              matcher_detail::describe(absolute_tolerance) + ", relative tolerance " +
                              matcher_detail::describe(relative_tolerance) + ")"};
        }
    };
}

template<class Needle>
auto contains(Needle&& needle) {
    using Value = std::decay_t<Needle>;
    return [wanted = Value(std::forward<Needle>(needle))](const auto& range) -> MatchResult {
        using std::begin;
        using std::end;
        if constexpr (requires { begin(range); end(range); }) {
            std::size_t index = 0;
            auto it = begin(range);
            const auto last = end(range);
            for (; it != last; ++it, ++index) {
                if constexpr (requires { { *it == wanted } -> std::convertible_to<bool>; }) {
                    if (static_cast<bool>(*it == wanted)) return {true, {}};
                } else {
                    return {false, "range elements cannot be compared with " +
                                      matcher_detail::describe(wanted)};
                }
            }
            // The traversal already counted the inspected elements. Do not
            // restart a range just to format its mismatch.
            return {false, "range range(size=" + std::to_string(index) + ") does not contain " +
                              matcher_detail::describe(wanted)};
        } else {
            return {false, "actual value is not a range"};
        }
    };
}

// Explicit initializer_list input is copied into owned values. Other range
// value/view types retain their normal capture ownership semantics.
template<class ExpectedRange>
auto range_equal(ExpectedRange&& expected) {
    return [wanted = matcher_detail::expected_range(std::forward<ExpectedRange>(expected))](const auto& actual) -> MatchResult {
        using std::begin;
        using std::end;
        if constexpr (requires { begin(actual); end(actual); begin(wanted); end(wanted); }) {
            auto left = begin(actual);
            auto right = begin(wanted);
            const auto left_end = end(actual);
            const auto right_end = end(wanted);
            std::size_t index = 0;
            for (; left != left_end && right != right_end; ++left, ++right, ++index) {
                if constexpr (requires { { *left == *right } -> std::convertible_to<bool>; }) {
                    if (!static_cast<bool>(*left == *right))
                        return {false, "ranges differ at index " + std::to_string(index) +
                            ": expected " + matcher_detail::describe(*right) + ", got " +
                            matcher_detail::describe(*left)};
                } else {
                    return {false, "range elements cannot be compared at index " +
                                      std::to_string(index)};
                }
            }
            if (left == left_end && right == right_end) return {true, {}};
            if (left == left_end)
                return {false, "actual range ended at index " + std::to_string(index) +
                                  " while expected range had more elements"};
            return {false, "actual range has more elements; first extra index " +
                              std::to_string(index)};
        } else {
            return {false, "range comparison requires two ranges"};
        }
    };
}

// Records matcher failures through the supplied Context, preserving the
// assertion's source location and fatality. The matcher itself may be move-only.
template<class Actual, class Matcher>
bool check_that(Context& context, Actual&& actual, Matcher&& matcher,
                std::string_view expression,
                SourceLocation source = SourceLocation::current()) {
    auto result = std::invoke(std::forward<Matcher>(matcher), actual);
    return context.check(result.matched, expression, std::move(source), result.detail);
}

template<class Actual, class Matcher>
void require_that(Context& context, Actual&& actual, Matcher&& matcher,
                  std::string_view expression,
                  SourceLocation source = SourceLocation::current()) {
    auto result = std::invoke(std::forward<Matcher>(matcher), actual);
    context.require(result.matched, expression, std::move(source), result.detail);
}

} // namespace cx::test
