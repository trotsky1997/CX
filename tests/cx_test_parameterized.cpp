// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parameterized.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
struct MoveOnlyValue {
    explicit MoveOnlyValue(int input) : number(input) {}
    MoveOnlyValue(MoveOnlyValue&&) = default;
    MoveOnlyValue(const MoveOnlyValue&) = delete;
    MoveOnlyValue& operator=(const MoveOnlyValue&) = delete;
    int number;
};

struct SampleFixture final : cx::test::Fixture {
    void body(cx::test::Context&) override {}
};
} // namespace

CX_TEST("cx_parameterized", "registers_explicit_named_cases") {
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

CX_TEST("cx_parameterized", "supports_shared_immutable_move_only_values_and_fixture_factory") {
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

CX_TEST("cx_parameterized", "duplicate_case_names_are_reported_by_registry") {
    cx::test::Registry local;
    std::vector<cx::test::ParameterCase<int>> cases;
    cases.emplace_back("same", 1);
    cases.emplace_back("same", 2);
    cases.emplace_back("later", 3);
    unsigned callbacks = 0;
    const bool added = cx::test::add_parameterized<int>(
        local, "duplicates", "example", std::move(cases),
        [&](cx::test::Context&, const int&) {++callbacks;});
    CX_CHECK(local.tests().size() == 3); // retain duplicate registrations for diagnostics
    CX_CHECK(local.issues().size() == 1);
    const auto result = cx::test::Runner{}.run(local);
    CX_CHECK(result.exit_code() == 2 && result.tests.empty() && callbacks == 0);
    CX_CHECK(!added);
    CX_CHECK(!local.issues().empty());
}

CX_TEST("cx_parameterized", "empty callback records original registration metadata") {
    using namespace cx::test;
    Registry local;
    std::vector<ParameterCase<int>> cases;
    cases.emplace_back("owned", 9);
    CX_CHECK(!add_parameterized<int>(local, "metadata", "base", std::move(cases),
        ParameterBody<int>{}, {"owner.cpp", "register", 22, 4}, {"unit"}));
    CX_REQUIRE(local.issues().size() == 1);
    const auto& issue = local.issues().front();
    CX_CHECK(issue.info.suite == "metadata" && issue.info.name == "base");
    CX_CHECK(issue.info.source.file == "owner.cpp" && issue.info.source.line == 22);
    CX_CHECK(issue.info.tags == std::vector<std::string>{"unit"});
    CX_CHECK(issue.message == "a test body or fixture factory must be supplied");
    const auto result = run(local);
    CX_CHECK(result.exit_code() == 2 && result.tests.empty());
}
