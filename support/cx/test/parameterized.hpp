// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/unit.hpp"
#include "cx/test/detail/fixture_lifecycle.hpp"

#include <concepts>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::test {

// Values are stored once in shared immutable state. Each invocation receives a
// const reference to the same case value, so move-only inputs are supported and
// the value remains alive for as long as its registered callback is retained.
template<class T>
struct ParameterCase {
    std::string name;
    std::shared_ptr<const T> value;

    template<class U>
        requires std::constructible_from<T, U&&>
    ParameterCase(std::string case_name, U&& input)
        : name(std::move(case_name)),
          value(std::make_shared<const T>(std::forward<U>(input))) {}
};

template<class T>
using ParameterBody = std::function<void(Context&, const T&)>;

namespace detail {
inline std::string parameterized_name(std::string_view base, std::string_view subcase) {
    // Length-prefixing keeps this composition unambiguous, including when
    // either component contains separators or UTF-8 bytes.
    return std::string(base) + "/case:" + std::to_string(subcase.size()) + ":" + std::string(subcase);
}
} // namespace detail

// The caller supplies all named cases explicitly. The returned boolean follows
// Registry::add_function: false indicates a registration issue was recorded by
// the registry (for example, a duplicate or invalid case name).
template<class T>
bool add_parameterized(Registry& target, std::string_view suite, std::string_view name,
                       std::vector<ParameterCase<T>> cases, ParameterBody<T> body,
                       SourceLocation source = SourceLocation::current(),
                       std::vector<std::string> tags = {}, FixtureFactory factory = {}) {
    if (!body) {
        TestInfo info{std::string(suite), std::string(name), stable_id(suite, name), source, tags};
        return target.add(TestCase{std::move(info), {}});
    }

    bool all_registered = true;
    for (auto& item : cases) {
        const std::string case_name = detail::parameterized_name(name, item.name);
        auto value = item.value;
        TestFunction callback = [body, value = std::move(value), factory](Context& context) {
            if (!value) {
                context.fail("parameter case has no value", SourceLocation::current(), true);
                return;
            }
            if (factory) {
                detail::run_scoped_fixture(context, factory, [&](Fixture&) {
                    body(context, *value);
                });
            } else {
                body(context, *value);
            }
        };
        all_registered = target.add_function(suite, case_name, std::move(callback), source, tags) && all_registered;
    }
    return all_registered;
}

template<class T, class Range>
    requires requires(const Range& range) { range.begin(); range.end(); }
bool add_parameterized(Registry& target, std::string_view suite, std::string_view name,
                       const Range& cases, ParameterBody<T> body,
                       SourceLocation source = SourceLocation::current(),
                       std::vector<std::string> tags = {}, FixtureFactory factory = {}) {
    std::vector<ParameterCase<T>> owned;
    for (const auto& item : cases) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(item)>, ParameterCase<T>>)
            owned.push_back(item); // retain the existing immutable owned value
        else
            owned.emplace_back(item.name, item.value);
    }
    return add_parameterized<T>(target, suite, name, std::move(owned), std::move(body),
                                std::move(source), std::move(tags), std::move(factory));
}

} // namespace cx::test
