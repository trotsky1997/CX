// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized_named_fixture.hpp"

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
            context.check((*value == 3 && name == "numbers/case:13:name:8:positive") ||
                          (*value == -4 && name == "numbers/case:13:name:8:negative"),
                          "value and deterministic name agree");
            numbers.state = 11;
        }, SourceLocation::current(), {"fixture"});
}();

CX_TEST(NamedFixture, registration_result) {
    CX_CHECK(registration.ok());
    CX_CHECK(registration.registered == 2);
}

CX_TEST(NamedFixture, invalid_and_duplicate_names) {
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
        if (info.name == "base/case:8:name:3:a:b") found = true;
    }
    CX_CHECK(found);
}

CX_TEST(NamedFixture, missing_dependencies) {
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
} // namespace

int main() {
    return cx::test::run(cx::test::registry()).exit_code();
}
