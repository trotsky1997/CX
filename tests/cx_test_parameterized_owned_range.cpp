// SPDX-License-Identifier: Apache-2.0
#include <cx/test/parameterized.hpp>
#include <array>
#include <cassert>
#include <memory>
#include <string>
#include <vector>

using namespace cx::test;

int main() {
    using Value = std::unique_ptr<int>;
    std::weak_ptr<const Value> first;
    std::vector<int> values;
    {
        Registry registry;
        {
            const std::array<ParameterCase<Value>,2> cases{
                ParameterCase<Value>("left", std::make_unique<int>(7)),
                ParameterCase<Value>("right", std::make_unique<int>(9))};
            first = cases[0].value;
            assert(add_parameterized<Value>(registry, "range", "owned", cases,
                [&](Context&, const Value& value) { values.push_back(*value); }));
        }
        assert(!first.expired());
        RunOptions options;
        options.repeat = 2;
        auto result = Runner{}.run(registry, options);
        assert(result.ok() && result.selected == 2 && result.passed == 4);
        assert((values == std::vector<int>{7,9,7,9}));
    }
    assert(first.expired());

    // Plain range rows still copy their own typed values into registered ownership.
    struct Plain { std::string name; int value; };
    Registry raw;
    std::array<Plain,2> rows{{{"a",3},{"b",5}}};
    values.clear();
    assert(add_parameterized<int>(raw,"range","plain",rows,
        [&](Context&, const int& value) { values.push_back(value); }));
    rows[0].value = 100;
    assert(Runner{}.run(raw).ok());
    assert((values == std::vector<int>{3,5}));

    Registry missing;
    std::array<ParameterCase<Value>,1> invalid{
        ParameterCase<Value>("missing",std::make_unique<int>(11))};
    invalid[0].value.reset();
    assert(add_parameterized<Value>(missing,"range","invalid",invalid,
        [](Context&, const Value&) { assert(false); }));
    const auto failure = Runner{}.run(missing);
    assert(failure.failed == 1 && failure.exit_code() == 1);
    assert(failure.tests.front().events.front().message == "parameter case has no value");
}
