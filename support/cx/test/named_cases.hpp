// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/parameterized.hpp"
#include "cx/test/fixture_hooks.hpp"

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::test {

inline constexpr std::size_t named_case_name_limit = 256;

struct NamedCaseIssue {
    std::size_t index;
    std::string name;
    std::string message;
};

struct NamedCaseRegistration {
    std::size_t registered = 0;
    std::vector<NamedCaseIssue> issues;
    bool ok() const noexcept { return issues.empty(); }
};

// A named case owns its input. ParameterCase stores it through shared immutable
// state when registered, so move-only values stay alive with the callback.
template<class T>
using NamedCase = ParameterCase<T>;

namespace detail {
inline bool named_case_valid_name(std::string_view name) {
    if (name.empty() || name.size() > named_case_name_limit) return false;
    for (unsigned char byte : name) {
        if (byte < 0x20 || byte == 0x7f) return false;
    }
    return true;
}

inline std::string named_case_label(std::string_view name) {
    return "name:" + std::to_string(name.size()) + ":" + std::string(name);
}
} // namespace detail

// Registers one parameterized test per named case. Invalid and duplicate names
// are reported with their input index and do not prevent later cases registering.
// Registry failures are also attached to the corresponding case in the result.
template<class T>
NamedCaseRegistration add_named_cases(Registry& target, std::string_view suite,
                                      std::string_view name, std::vector<NamedCase<T>> cases,
                                      ParameterBody<T> body,
                                      SourceLocation source = SourceLocation::current(),
                                      std::vector<std::string> tags = {},
                                      FixtureFactory factory = {}) {
    NamedCaseRegistration result;
    if (!body) {
        result.issues.push_back({0, {}, "Missing named case callback"});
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
        auto test_name = detail::parameterized_name(name, detail::named_case_label(item.name));
        auto value = std::move(item.value);
        TestFunction callback = [body, value = std::move(value), factory](Context& context) {
            if (factory) {
                detail::run_scoped_fixture(context,factory,[&](Fixture&){body(context,*value);});
            } else {
                body(context, *value);
            }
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
