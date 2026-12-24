// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/named_cases.hpp"
#include "cx/test/fixture_hooks.hpp"

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::test {
namespace detail {
std::string named_fixture_test_name(std::string_view base, std::string_view name);
}

// Register one test per named value. Each invocation constructs its own fixture.
// Values remain owned by the registered callbacks, including move-only values.
// The supplied body replaces Fixture::body and receives the live fixture.
template<class T>
NamedCaseRegistration add_named_scoped_parameterized(
    Registry& target, std::string_view suite, std::string_view name,
    std::vector<NamedCase<T>> cases, FixtureFactory factory,
    FixtureParameterBody<T> body,
    SourceLocation source = SourceLocation::current(),
    std::vector<std::string> tags = {}) {
    NamedCaseRegistration result;
    if (!factory || !body) {
        result.issues.push_back({0, {}, !factory ? "Missing fixture factory" : "Missing named fixture callback"});
        return result;
    }

    std::set<std::string> seen;
    for (std::size_t index = 0; index < cases.size(); ++index) {
        auto& item = cases[index];
        if (!detail::named_case_valid_name(item.name)) {
            result.issues.push_back({index, item.name, "Invalid case name"});
            continue;
        }
        if (!seen.insert(item.name).second) {
            result.issues.push_back({index, item.name, "Duplicate case name"});
            continue;
        }
        if (!item.value) {
            result.issues.push_back({index, item.name, "Case has no value"});
            continue;
        }

        auto test_name = detail::named_fixture_test_name(name, item.name);
        auto value = std::move(item.value);
        TestFunction callback = [factory, body, value = std::move(value)](Context& context) {
            detail::run_scoped_fixture(context, factory, [&](Fixture& fixture) {
                body(context, fixture, *value);
            });
        };
        if (target.add_function(suite, test_name, std::move(callback), source, tags)) {
            ++result.registered;
        } else {
            result.issues.push_back({index, item.name, "Registry rejected case"});
        }
    }
    return result;
}

} // namespace cx::test
