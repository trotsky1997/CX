// SPDX-License-Identifier: Apache-2.0
#include "cx/test/named_cases.hpp"
#include "cx/test/report.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace cx::test;

namespace {
struct MoveOnly {
    explicit MoveOnly(int input) : value(input) {}
    MoveOnly(MoveOnly&&) = default;
    MoveOnly& operator=(MoveOnly&&) = default;
    MoveOnly(const MoveOnly&) = delete;
    MoveOnly& operator=(const MoveOnly&) = delete;
    int value;
};

class FailedContext {
public:
    static bool failed(const Context& context) { return context.failed(); }
};
}

CX_TEST(NamedCases, OwnsMoveOnlyValuesAndUsesMeaningfulLabels) {
    Registry registry;
    std::vector<NamedCase<std::unique_ptr<int>>> cases;
    cases.emplace_back("small input", std::make_unique<int>(7));
    cases.emplace_back("large/input", std::make_unique<int>(42));
    auto registration = add_named_cases<std::unique_ptr<int>>(
        registry, "Named", "Pointer", std::move(cases),
        [](Context& context, const std::unique_ptr<int>& value) {
            context.check(value && *value > 0, "value is present and positive");
        });

    CX_CHECK(registration.ok());
    CX_CHECK(registration.registered == 2);
    CX_CHECK(registry.tests().size() == 2);
    CX_CHECK(registry.tests()[0].info.name == "Pointer/case:18:name:11:small input");
    CX_CHECK(registry.tests()[1].info.name == "Pointer/case:21:name:10:large/input");
}

CX_TEST(NamedCases, ReportsInvalidDuplicateAndRegistrationIssues) {
    Registry registry;
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("same", 1);
    cases.emplace_back("same", 2);
    cases.emplace_back("bad\nname", 3);
    auto result = add_named_cases<int>(registry, "Named", "Numbers", std::move(cases),
        [](Context&, const int&) {});
    CX_CHECK(result.registered == 1);
    CX_CHECK(result.issues.size() == 2);
    CX_CHECK(result.issues[0].index == 1);
    CX_CHECK(result.issues[0].message == "Duplicate case name");
    CX_CHECK(result.issues[1].index == 2);
    CX_CHECK(result.issues[1].message == "Invalid case name");

    std::vector<NamedCase<int>> duplicate_registration;
    duplicate_registration.emplace_back("same", 4);
    auto rejected = add_named_cases<int>(registry, "Named", "Numbers", std::move(duplicate_registration),
        [](Context&, const int&) {});
    CX_CHECK(rejected.registered == 0);
    CX_CHECK(rejected.issues.size() == 1);
    CX_CHECK(rejected.issues[0].message == "Registry rejected case");
}

CX_TEST(NamedCases, MissingBodyIsAttachedAsAnIssue) {
    Registry registry;
    auto result = add_named_cases<int>(registry, "Named", "Empty", {}, {});
    CX_CHECK(!result.ok());
    CX_CHECK(result.registered == 0);
    CX_CHECK(result.issues.size() == 1);
    CX_CHECK(result.issues[0].message == "Missing named case callback");
    CX_CHECK(registry.tests().empty());
}

CX_TEST(NamedCases, FailureReportKeepsNamedTestAndAssertionData) {
    Registry registry;
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("expected failure", 0);
    auto result = add_named_cases<int>(registry, "Named", "Check", std::move(cases),
        [](Context& context, const int& value) {
            context.check(value != 0, "value != 0", SourceLocation{"named_cases.cpp", "named body", 73, 9}, "zero is invalid");
        });
    CX_CHECK(result.ok());
    CX_CHECK(registry.tests().size() == 1);
    TestResult test;
    test.info = registry.tests()[0].info;
    test.status = Status::failed;
    test.body_started = true;
    test.body_completed = true;
    test.events.push_back({EventKind::assertion, Phase::body,
        SourceLocation{"named_cases.cpp", "named body", 73, 9}, "value != 0", "zero is invalid", false, false});
    RunResult run;
    run.tests.push_back(test);
    run.selected = 1;
    run.failed = 1;
    const auto report = format_report(run, ReportFormat::json);
    CX_CHECK(report.find("Check/case:25:name:14:expected failure") != std::string::npos);
    CX_CHECK(report.find("value != 0") != std::string::npos);
    CX_CHECK(report.find("zero is invalid") != std::string::npos);
    CX_CHECK(report.find("named_cases.cpp") != std::string::npos);
}
