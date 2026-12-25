// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized_named_fixture.hpp"

#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace cx::test;

struct NumberFixture final : Fixture {
    int state = 0;
    void set_up(Context&) override { state = 10; }
    void body(Context& context) override { context.fail("Unexpected fixture body"); }
    void tear_down(Context& context) override {
        context.check(state == 11, "fixture body ran before teardown");
        state = 0;
    }
};

const auto registration = [] {
    std::vector<NamedCase<std::unique_ptr<int>>> cases;
    cases.emplace_back("positive", std::make_unique<int>(3));
    cases.emplace_back("negative", std::make_unique<int>(-4));
    return add_named_scoped_parameterized<std::unique_ptr<int>>(
        registry(), "NamedFixture", "numbers", std::move(cases),
        [] { return std::make_unique<NumberFixture>(); },
        [](Context& context, Fixture& fixture, const std::unique_ptr<int>& value) {
            auto& numbers = static_cast<NumberFixture&>(fixture);
            context.require(numbers.state == 10, "fresh fixture");
            context.require(static_cast<bool>(value), "owned value exists");
            const auto& name = context.info().name;
            context.check((*value == 3 && name == "numbers/case:15:name:8:positive") ||
                          (*value == -4 && name == "numbers/case:15:name:8:negative"),
                          "value and deterministic name agree");
            numbers.state = 11;
        }, SourceLocation::current(), {"fixture"});
}();

CX_TEST("NamedFixture", "registration_result") {
    CX_CHECK(registration.ok());
    CX_CHECK(registration.registered == 2);
}

CX_TEST("NamedFixture", "invalid_and_duplicate_names") {
    Registry local;
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("a:b", 1);
    cases.emplace_back("a:b", 2);
    cases.emplace_back("", 3);
    cases.emplace_back("line\n", 4);
    cases.emplace_back("last", 5);
    cases.emplace_back("missing", 6);
    cases.back().value.reset();
    const auto result = add_named_scoped_parameterized<int>(
        local, "suite", "base", std::move(cases),
        [] { return std::make_unique<NumberFixture>(); },
        [](Context&, Fixture&, const int&) {});
    CX_CHECK(!result.ok());
    CX_CHECK(result.registered == 2);
    CX_REQUIRE(result.issues.size() == 4);
    CX_CHECK(result.issues[0].index == 1);
    CX_CHECK(result.issues[0].message == "Duplicate case name");
    CX_CHECK(result.issues[1].index == 2);
    CX_CHECK(result.issues[2].index == 3);
    CX_CHECK(result.issues[3].index == 5);
    const auto tests = local.list();
    CX_REQUIRE(tests.size() == 2);
    bool found = false;
    for (const auto& info : tests) {
        if (info.name == "base/case:10:name:3:a:b") found = true;
    }
    CX_CHECK(found);
}

CX_TEST("NamedFixture", "missing_dependencies") {
    Registry local;
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("one", 1);
    const auto no_factory = add_named_scoped_parameterized<int>(
        local, "suite", "base", cases, {}, [](Context&, Fixture&, const int&) {});
    const auto no_body = add_named_scoped_parameterized<int>(
        local, "suite", "base", std::move(cases),
        [] { return std::make_unique<NumberFixture>(); }, {});
    CX_CHECK(!no_factory.ok());
    CX_CHECK(!no_body.ok());
    CX_CHECK(local.tests().empty());
}
CX_TEST("NamedFixture", "selected_move_only_owner_lifetime") {
    int constructed = 0, destroyed = 0, invoked = 0;
    struct FixtureCounter final : Fixture {
        int& destroyed;
        FixtureCounter(int& constructed, int& count) : destroyed(count) { ++constructed; }
        ~FixtureCounter() override { ++destroyed; }
        void body(Context& context) override { context.fail("unexpected standalone body"); }
    };
    std::weak_ptr<const std::unique_ptr<int>> owner;
    {
        Registry local;
        {
            std::vector<NamedCase<std::unique_ptr<int>>> cases;
            cases.emplace_back("selected", std::make_unique<int>(8));
            cases.emplace_back("other", std::make_unique<int>(9));
            owner = cases.front().value;
            const auto registered = add_named_scoped_parameterized<std::unique_ptr<int>>(
                local, "suite", "base", std::move(cases),
                [&] { return std::make_unique<FixtureCounter>(constructed, destroyed); },
                [&](Context& context, Fixture&, const std::unique_ptr<int>& value) {
                    context.require(value && *value == 8, "selected owned value");
                    ++invoked;
                });
            CX_REQUIRE(registered.ok() && registered.registered == 2);
        }
        CX_CHECK(!owner.expired());
        CX_CHECK(constructed == 0);
        RunOptions options;
        options.repeat = 2;
        options.filter = [](const TestInfo& info) {
            return info.name == "base/case:15:name:8:selected";
        };
        auto run_result = run(local, options);
        CX_CHECK(run_result.ok());
        CX_CHECK(run_result.passed == 2);
        CX_CHECK(constructed == 2 && destroyed == 2 && invoked == 2);
        CX_CHECK(!owner.expired());
    }
    CX_CHECK(owner.expired());
}
} // namespace

int main() {
    const auto result = cx::test::run(cx::test::registry());
    for (const auto& test : result.tests) {
        if (test.status != cx::test::Status::failed) continue;
        for (const auto& event : test.events)
            if (!event.passed)
                std::cerr << test.info.name << ": " << event.expression
                          << " " << event.message << '\n';
    }
    return result.exit_code();
}
