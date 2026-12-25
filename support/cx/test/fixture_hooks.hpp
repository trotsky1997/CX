// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/parameterized.hpp"

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::test {


// Register a fresh fixture for every parameter and every repetition. The
// parameter body replaces Fixture::body and receives the live fixture.
template<class T>
using FixtureParameterBody = std::function<void(Context&, Fixture&, const T&)>;

template<class T>
bool add_scoped_parameterized(Registry& target, std::string_view suite, std::string_view name,
                              std::vector<ParameterCase<T>> cases, FixtureFactory factory,
                              FixtureParameterBody<T> body,
                              SourceLocation source = SourceLocation::current(),
                              std::vector<std::string> tags = {}) {
    if (!factory || !body) {
        TestInfo info{std::string(suite), std::string(name), stable_id(suite, name), source, tags};
        return target.add(TestCase{std::move(info), {}});
    }
    bool registered = true;
    for (auto& item : cases) {
        auto case_name = detail::parameterized_name(name, item.name);
        auto value = std::move(item.value);
        TestFunction callback = [factory, body, value = std::move(value)](Context& context) {
            if (!value) {
                context.fail("parameter case has no value");
                return;
            }
            detail::run_scoped_fixture(context, factory, [&](Fixture& fixture) {
                body(context, fixture, *value);
            });
        };
        registered = target.add_function(suite, case_name, std::move(callback), source, tags) && registered;
    }
    return registered;
}

} // namespace cx::test
