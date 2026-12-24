// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/named_cases.hpp"
#include "cx/test/property.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::test {

// Register one property test for each caller-supplied named case. The generator
// receives (const case value&, PropertyRandom&, zero-based trial); the predicate
// receives (const case value&, const generated sample&). Each registered case
// gets a deterministic seed from the requested base seed and registration order.
// Failures retain check_property's seed/trial/counterexample detail and are
// attached to the named case's normal registry test result.
template<class Case, class Generator, class Predicate,
         class Shrink = NoPropertyShrink, class Describe = NoPropertyDescription>
NamedCaseRegistration add_parameterized_property_cases(
    Registry& target, std::string_view suite, std::string_view name,
    std::vector<NamedCase<Case>> cases, Generator generator, Predicate predicate,
    PropertyOptions options = {}, Shrink shrink = {}, Describe describe = {},
    SourceLocation source = SourceLocation::current(),
    std::vector<std::string> tags = {}, FixtureFactory factory = {}) {
    struct BoundCase {
        std::shared_ptr<const Case> input;
        std::uint64_t seed;
    };
    std::vector<NamedCase<BoundCase>> bound;
    bound.reserve(cases.size());
    PropertyRandom seeds(options.seed);
    for(auto& item:cases) {
        const auto seed=seeds.next();
        const bool present=static_cast<bool>(item.value);
        bound.emplace_back(std::move(item.name),BoundCase{std::move(item.value),seed?seed:1});
        if(!present) bound.back().value.reset();
    }
    auto body = [generator = std::move(generator), predicate = std::move(predicate),
                 options, shrink = std::move(shrink), describe = std::move(describe)]
        (Context& context, const BoundCase& bound_case) mutable {
        const auto& parameter=*bound_case.input;
        auto case_generator = [&generator, &parameter](PropertyRandom& random, std::size_t trial) {
            return std::invoke(generator, parameter, random, trial);
        };
        auto case_predicate = [&predicate, &parameter](const auto& sample) {
            return std::invoke(predicate, parameter, sample);
        };
        auto named_options=options;
        named_options.seed=bound_case.seed;
        check_property(context, case_generator, case_predicate, named_options, shrink, describe);
    };
    return add_named_cases<BoundCase>(target, suite, name, std::move(bound),
                                     std::move(body), std::move(source),
                                     std::move(tags), std::move(factory));
}

} // namespace cx::test
