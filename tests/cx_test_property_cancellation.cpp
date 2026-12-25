// SPDX-License-Identifier: Apache-2.0
#include <cx/test/property.hpp>
#include <cassert>
#include <stop_token>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

void scenario(bool cancel_generator, bool cancel_predicate, bool predicate_value) {
    Registry registry;
    std::stop_source stop;
    int generated = 0, predicates = 0, shrinks = 0;
    assert(registry.add_function("property", "one", [&](Context& ctx) {
        const auto passed = check_property(ctx, [&](PropertyRandom&, std::size_t) {
            ++generated;
            if (cancel_generator) stop.request_stop();
            return 7;
        }, [&](int n) {
            assert(n == 7);
            ++predicates;
            if (cancel_predicate) stop.request_stop();
            return predicate_value;
        }, {19, 1, 8}, [&](int) {
            ++shrinks;
            return std::vector<int>{};
        }, [](int n) { return std::to_string(n); });
        assert(passed == (!cancel_generator && !cancel_predicate && predicate_value));
    }));
    RunOptions options;
    options.stop = stop.get_token();
    auto result = Runner{}.run(registry, options);
    assert(result.tests.size() == 1 && generated == 1 && shrinks == 0);
    assert(predicates == (cancel_generator ? 0 : 1));
    if (!cancel_generator && !cancel_predicate) {
        assert(result.ok() && result.passed == 1);
        return;
    }
    assert(result.cancelled && result.exit_code() == 2 && result.failed == 1);
    const auto& events = result.tests[0].events;
    assert(events.size() == 1 && !events[0].passed);
    assert(events[0].message.find("seed=19 trial=0") != std::string::npos);
    if (!cancel_generator && !predicate_value) {
        assert(events[0].expression == "property");
        assert(events[0].message.find("shrink_attempts=0 counterexample=7") != std::string::npos);
    } else {
        assert(events[0].expression == "property cancelled");
    }
}
}
int main() {
    scenario(true, false, true);
    scenario(false, true, true);
    scenario(false, true, false);
    scenario(false, false, true);
}
