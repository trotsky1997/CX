// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
struct MoveOnlyValue {
    explicit MoveOnlyValue(int input) : number(input) {}
    MoveOnlyValue(const MoveOnlyValue&) = delete;
    MoveOnlyValue& operator=(const MoveOnlyValue&) = delete;
    int number;
};

struct SampleFixture final : cx::test::Fixture {
    void body(cx::test::Context&) override {}
};
} // namespace

CX_TEST(cx_parameterized, registers_explicit_named_cases) {
    cx::test::Registry local;
    std::vector<cx::test::ParameterCase<int>> cases;
    cases.emplace_back("small", 3);
    cases.emplace_back("large", 8);
    int observed = 0;
    const bool added = cx::test::add_parameterized<int>(
        local, "numbers", "positive", std::move(cases),
        [&](cx::test::Context& context, const int& value) {
            observed += value;
            context.check(value > 0, "value > 0");
        });
    CX_CHECK(added);
    CX_CHECK(local.tests().size() == 2);
    CX_CHECK(local.tests()[0].info.id != local.tests()[1].info.id);
    const auto result = cx::test::Runner{}.run(local);
    CX_CHECK(result.tests.size() == 2);
    CX_CHECK(observed == 11);
}

CX_TEST(cx_parameterized, supports_shared_immutable_move_only_values_and_fixture_factory) {
    cx::test::Registry local;
    std::vector<cx::test::ParameterCase<MoveOnlyValue>> cases;
    cases.emplace_back("owned", MoveOnlyValue{12});
    int observed = 0;
    const bool added = cx::test::add_parameterized<MoveOnlyValue>(
        local, "move-only", "input", std::move(cases),
        [&](cx::test::Context&, const MoveOnlyValue& value) { observed = value.number; },
        cx::test::SourceLocation::current(), {},
        [] { return std::make_unique<SampleFixture>(); });
    CX_CHECK(added);
    const auto result = cx::test::Runner{}.run(local);
    CX_CHECK(result.tests.size() == 1);
    CX_CHECK(observed == 12);
}

CX_TEST(cx_parameterized, duplicate_case_names_are_reported_by_registry) {
    cx::test::Registry local;
    std::vector<cx::test::ParameterCase<int>> cases;
    cases.emplace_back("same", 1);
    cases.emplace_back("same", 2);
    const bool added = cx::test::add_parameterized<int>(
        local, "duplicates", "example", std::move(cases),
        [](cx::test::Context&, const int&) {});
    CX_CHECK(!added);
    CX_CHECK(!local.issues().empty());
}
