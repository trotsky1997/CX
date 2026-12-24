// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized_property_cases.hpp"

#include <cstdint>
#include <cassert>
#include <string>
#include <vector>

namespace {

// Source-only fixtures for downstream test runners. They exercise named case
// ownership, per-case property generation, deterministic seeds, and failure
// details without depending on snapshots or the process-global registry.
struct PropertyCaseConfig {
    std::uint64_t upper;
};

void register_parameterized_property_fixtures(cx::test::Registry& registry) {
    using namespace cx::test;
    std::vector<NamedCase<PropertyCaseConfig>> cases;
    cases.emplace_back("small-range", PropertyCaseConfig{7});
    cases.emplace_back("wide-range", PropertyCaseConfig{31});

    PropertyOptions options;
    options.seed = 0x123456789abcdef0ULL;
    options.trials = 24;
    options.max_shrinks = 8;

    (void)add_parameterized_property_cases(
        registry, "parameterized-property", "bounded sample", std::move(cases),
        [](const PropertyCaseConfig& config, PropertyRandom& random, std::size_t) {
            return random.below(config.upper);
        },
        [](const PropertyCaseConfig& config, std::uint64_t sample) {
            return sample < config.upper;
        },
        options,
        NoPropertyShrink{},
        [](std::uint64_t sample) { return std::to_string(sample); });
}

} // namespace

int main(){
    cx::test::Registry registry;
    register_parameterized_property_fixtures(registry);
    const auto result=cx::test::run(registry);
    assert(result.passed==2 && result.failed==0 && result.tests.size()==2);
}
