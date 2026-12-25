// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized_property_cases.hpp"
#include "cx/test/runner_main.hpp"
#include <iostream>

#include <cstdint>
#include <memory>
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

void test_named_property_registration_order_seed_and_replay() {
    using namespace cx::test;
    Registry registry;
    constexpr std::uint64_t base = 42;
    PropertyRandom seeds(base);
    const auto first_seed = seeds.next();
    const auto second_seed = seeds.next();
    assert(first_seed != second_seed);
    PropertyRandom expected_first(first_seed), expected_second(second_seed);
    const auto first_sample = expected_first.next();
    const auto second_sample = expected_second.next();
    std::vector<std::pair<int, std::uint64_t>> seen;
    std::weak_ptr<const std::unique_ptr<int>> owner;
    {
        std::vector<NamedCase<std::unique_ptr<int>>> rows;
        // Deliberately reverse lexicographic execution order.
        rows.emplace_back("omega", std::make_unique<int>(7));
        rows.emplace_back("alpha", std::make_unique<int>(31));
        owner = rows.front().value;
        const auto registration = add_parameterized_property_cases(
            registry, "parameterized-property", "seed", std::move(rows),
            [&](const std::unique_ptr<int>& parameter, PropertyRandom& random, std::size_t trial) {
                assert(parameter && trial == 0);
                const auto sample = random.next();
                seen.emplace_back(*parameter, sample);
                return sample;
            },
            [](const std::unique_ptr<int>& input, std::uint64_t) {
                assert(input);
                return false;
            }, PropertyOptions{base, 4, 0}, NoPropertyShrink{},
            [](std::uint64_t sample) { return std::to_string(sample); });
        assert(registration.ok() && registration.registered == 2);
    }
    assert(!owner.expired() && seen.empty());
    RunOptions options;
    options.repeat = 2;
    const auto repeated = run(registry, options);
    assert(repeated.failed == 4 && repeated.tests.size() == 4);
    assert((seen == std::vector<std::pair<int, std::uint64_t>>{
        {31, second_sample}, {7, first_sample}, {31, second_sample}, {7, first_sample}}));
    for (const auto& test : repeated.tests) {
        const bool alpha = test.info.name == "seed/case:12:name:5:alpha";
        assert(alpha || test.info.name == "seed/case:12:name:5:omega");
        assert(test.events.size() == 1 && test.status == Status::failed);
        const auto seed = alpha ? second_seed : first_seed;
        const auto sample = alpha ? second_sample : first_sample;
        assert(test.events[0].message == "seed=" + std::to_string(seed) +
            " trial=0 shrink_attempts=0 counterexample=" + std::to_string(sample));
    }
    seen.clear();
    options.repeat = 1;
    options.filter = [](const TestInfo& info) { return info.name == "seed/case:12:name:5:omega"; };
    const auto filtered = run(registry, options);
    assert(filtered.failed == 1 && filtered.tests.size() == 1);
    assert((seen == std::vector<std::pair<int, std::uint64_t>>{{7, first_sample}}));
}

void test_named_property_shrink_detail() {
    using namespace cx::test;
    Registry registry;
    std::vector<NamedCase<int>> rows;
    rows.emplace_back("minimum", 12);
    std::vector<int> evaluated;
    auto registered = add_parameterized_property_cases(
        registry, "parameterized-property", "shrink", std::move(rows),
        [](const int& input, PropertyRandom&, std::size_t) { return input; },
        [&](const int& input, int value) {
            assert(input == 12);
            evaluated.push_back(value);
            return value < 3;
        }, PropertyOptions{42, 1, 4},
        [](int value) { return std::vector<int>{0, value / 2}; },
        [](int value) { return std::to_string(value); });
    assert(registered.ok() && registered.registered == 1);
    const auto result = run(registry);
    assert(result.failed == 1 && result.tests.size() == 1);
    assert((evaluated == std::vector<int>{12, 0, 6, 0, 3}));
    assert(result.tests[0].events.size() == 1);
    PropertyRandom seeds(42);
    assert(result.tests[0].events[0].message == "seed=" + std::to_string(seeds.next()) +
           " trial=0 shrink_attempts=4 counterexample=3");
}

void instrument_named_properties(cx::test::Registry& registry) {
    using namespace cx::test;
    std::vector<NamedCase<std::unique_ptr<int>>> cases;
    cases.emplace_back("omega",std::make_unique<int>(7));
    cases.emplace_back("alpha",std::make_unique<int>(31));
    auto result=add_parameterized_property_cases(registry,"NamedProperty","bounded",std::move(cases),
        [](const std::unique_ptr<int>& input,PropertyRandom& rng,std::size_t trial){
            assert(input && trial==0);
            const auto sample=30+int(rng.below(*input));
            std::cout<<"input:"<<*input<<";generated:"<<sample<<";";
            return sample;
        },[](const std::unique_ptr<int>& input,int candidate){
            assert(input);
            std::cout<<"predicate:"<<*input<<":"<<candidate<<";"; return candidate<25;
        },PropertyOptions{42,3,2},
        [](int sample){std::cout<<"shrink:"<<sample<<";"; return std::array{0,sample-1};},
        [](int sample){std::cout<<"describe:"<<sample<<";"; return std::to_string(sample);},
        SourceLocation::current(),{"named-properties"});
    assert(result.ok() && result.registered==2);
}
} // namespace

int main(int argc,char** argv){
    using namespace cx::test;
    if(argc>1) {
        Registry registry; instrument_named_properties(registry);
        return run_main(registry,argc,argv,std::cout,std::cerr);
    }
    cx::test::Registry registry;
    register_parameterized_property_fixtures(registry);
    const auto result=cx::test::run(registry);
    assert(result.passed==2 && result.failed==0 && result.tests.size()==2);
    test_named_property_registration_order_seed_and_replay();
    test_named_property_shrink_detail();
    Registry named; instrument_named_properties(named);
    RunOptions options; options.capture_output=true; options.repeat=2;
    const auto actual=run(named,options);
    assert(actual.failed==4 && actual.tests.size()==4);
    PropertyRandom seeds(42); const auto omega=seeds.next(),alpha=seeds.next();
    for(std::size_t index=0;index<2;++index) {
        const auto& first=actual.tests[index]; const auto& again=actual.tests[index+2];
        const bool is_alpha=first.info.name.ends_with("alpha");
        const auto seed=is_alpha?alpha:omega;
        PropertyRandom random(seed);
        const int initial=30+int(random.below(is_alpha?31:7));
        assert(first.events.size()==1 && !first.events[0].passed);
        assert(first.events[0].message=="seed="+std::to_string(seed)+" trial=0 shrink_attempts=2 counterexample="+std::to_string(initial-1));
        assert(first.output->stdout_bytes==again.output->stdout_bytes && first.events[0].message==again.events[0].message);
    }
}
