// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/core/error_context.hpp"
#include "cx/core/result.hpp"
#include "cx/test/matchers.hpp"

#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx::test {
namespace error_assertion_detail {

template<class T>
concept ResultLike = requires(const T& value) {
    { value.has_value() } -> std::convertible_to<bool>;
    value.error();
};

template<class E>
concept ErrorCodeLike = requires(const E& error) {
    { error.code() } -> std::convertible_to<std::string_view>;
};

template<class E>
concept ContextLike = requires(const E& error) {
    error.cause();
    error.frames();
};

template<class E>
constexpr decltype(auto) root_error(const E& error) noexcept {
    if constexpr (ContextLike<E>) return error.cause();
    else return (error);
}

template<class E>
std::string actual_code(const E& error) {
    const auto& root = root_error(error);
    if constexpr (ErrorCodeLike<std::remove_cvref_t<decltype(root)>>)
        return std::string(root.code());
    else
        return "<error has no code()>";
}

template<class E>
auto code_match(const E& error, std::string_view expected) -> MatchResult {
    const auto& root = root_error(error);
    if constexpr (ErrorCodeLike<std::remove_cvref_t<decltype(root)>>) {
        const std::string_view actual(root.code());
        if (actual == expected) return {true, {}};
        return {false, "expected error code \"" + std::string(expected) +
                       "\", got \"" + std::string(actual) + "\""};
    } else {
        return {false, "error does not expose code(); expected \"" + std::string(expected) + "\""};
    }
}

template<class E>
auto path_match(const E& error, std::span<const ContextEntry> expected) -> MatchResult {
    if constexpr (ContextLike<E>) {
        const auto actual = error.frames();
        const auto common = actual.size() < expected.size() ? actual.size() : expected.size();
        for (std::size_t i = 0; i < common; ++i) {
            if (!(actual[i] == expected[i]))
                return {false, "error context path differs at frame " + std::to_string(i)};
        }
        if (actual.size() != expected.size())
            return {false, "expected error context path with " + std::to_string(expected.size()) +
                           " frames, got " + std::to_string(actual.size())};
        if (error.truncated()) return {false, "error context path is truncated"};
        return {true, {}};
    } else {
        return {false, "error has no structured context path"};
    }
}

template<class Result>
MatchResult result_has_error(const Result& result) {
    if constexpr (ResultLike<Result>) {
        if (!result.has_value()) return {true, {}};
        return {false, "expected an error result, got a value"};
    } else return {false, "actual value is not a Result-like object"};
}

template<class Result>
MatchResult result_code(const Result& result, std::string_view expected) {
    if constexpr (ResultLike<Result>) {
        if (result.has_value()) return {false, "expected error code \"" + std::string(expected) + "\", got a value"};
        return code_match(result.error(), expected);
    } else return {false, "actual value is not a Result-like object"};
}

template<class Result>
MatchResult result_path(const Result& result, std::span<const ContextEntry> expected) {
    if constexpr (ResultLike<Result>) {
        if (result.has_value()) return {false, "expected an error context path, got a value"};
        return path_match(result.error(), expected);
    } else return {false, "actual value is not a Result-like object"};
}

} // namespace error_assertion_detail

// Matchers accept either an error value or a Result-like value.
inline auto has_error() {
    return [](const auto& actual) {
        return error_assertion_detail::result_has_error(actual);
    };
}

inline auto error_code_is(std::string_view expected) {
    return [expected = std::string(expected)](const auto& actual) {
        if constexpr (error_assertion_detail::ResultLike<std::remove_cvref_t<decltype(actual)>>)
            return error_assertion_detail::result_code(actual, expected);
        else
            return error_assertion_detail::code_match(actual, expected);
    };
}

inline auto error_path_is(std::span<const ContextEntry> expected) {
    return [expected = std::vector<ContextEntry>(expected.begin(), expected.end())](const auto& actual) {
        if constexpr (error_assertion_detail::ResultLike<std::remove_cvref_t<decltype(actual)>>)
            return error_assertion_detail::result_path(actual, expected);
        else
            return error_assertion_detail::path_match(actual, expected);
    };
}

// Assertion helpers preserve the caller's source location and report through Context.
template<class Result>
bool check_has_error(Context& context, const Result& result,
                     std::string_view expression = "has_error(result)",
                     SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_has_error(result);
    return context.check(match.matched, expression, std::move(source), match.detail);
}

template<class Result>
void require_has_error(Context& context, const Result& result,
                       std::string_view expression = "has_error(result)",
                       SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_has_error(result);
    context.require(match.matched, expression, std::move(source), match.detail);
}

template<class Result>
bool check_error_code(Context& context, const Result& result, std::string_view expected,
                      std::string_view expression = "error_code_is(result)",
                      SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_code(result, expected);
    return context.check(match.matched, expression, std::move(source), match.detail);
}

template<class Result>
void require_error_code(Context& context, const Result& result, std::string_view expected,
                        std::string_view expression = "error_code_is(result)",
                        SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_code(result, expected);
    context.require(match.matched, expression, std::move(source), match.detail);
}

template<class Result>
bool check_error_path(Context& context, const Result& result, std::span<const ContextEntry> expected,
                      std::string_view expression = "error_path_is(result)",
                      SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_path(result, expected);
    return context.check(match.matched, expression, std::move(source), match.detail);
}

template<class Result>
void require_error_path(Context& context, const Result& result, std::span<const ContextEntry> expected,
                        std::string_view expression = "error_path_is(result)",
                        SourceLocation source = SourceLocation::current()) {
    auto match = error_assertion_detail::result_path(result, expected);
    context.require(match.matched, expression, std::move(source), match.detail);
}

} // namespace cx::test
