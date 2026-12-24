// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_version_expression.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace cx::cps;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void expect_match(const Package& package, std::string_view expression, bool expected,
                  VersionExpressionLimits limits = {}) {
    auto result = evaluate_version_expression(package, expression, limits);
    if (!result) {
        std::cerr << "Expression: " << expression << "\nError: "
                  << result.error().code << ": " << result.error().message << '\n';
        std::exit(EXIT_FAILURE);
    }
    check(*result == expected, expression);
}

void expect_error(const Package& package, std::string_view expression,
                  std::string_view code, VersionExpressionLimits limits = {}) {
    auto result = evaluate_version_expression(package, expression, limits);
    check(!result, expression);
    check(result.error().code == code, expression);
    check(result.error().source == package.descriptor, "error source");
}

} // namespace

int main() {
    Package package;
    package.descriptor = Path("example.cps");
    package.name = "example";
    package.version = "2.4.0";
    package.compat_version = "2.1";

    expect_match(package, "", true);
    expect_match(package, " \t\n", true);
    expect_match(package, "2.2", true);
    expect_match(package, "2.0", false);
    expect_match(package, "2.5", false);
    expect_match(package, "== 2.4", true);
    expect_match(package, "== 2.2", false);
    expect_match(package, "!= 2.4.0", false);
    expect_match(package, "!= 2.2", true);
    expect_match(package, "< 2.5", true);
    expect_match(package, "< 2.4", false);
    expect_match(package, "<= 2.4", true);
    expect_match(package, "> 2.3", true);
    expect_match(package, "> 2.4", false);
    expect_match(package, ">= 2.4", true);
    expect_match(package, ">= 2.1 && < 3", true);
    expect_match(package, ">= 3 || == 2.4", true);
    expect_match(package, "== 2.4 || == 3 && == 4", true);
    expect_match(package, "(== 2.4 || == 3) && == 4", false);
    expect_match(package, "((2.2)) && (>=2.4 && <=2.4)", true);

    for (const auto expression : {"==", "=2.4", "!=", "2.4 &&", "|| 2.4",
                                  "(2.4", "2.4)", "()", "2.4 2.5",
                                  "2.4 | 2.5", "2.4 || || 2.5", "2.4 &&& 2.5"})
        expect_error(package, expression, "cps-version-expression");
    expect_error(package, "== nonsense", "invalid-version");
    expect_error(package, "== 2.4 || < nonsense", "invalid-version");
    expect_error(package, "== 3 && < nonsense", "invalid-version");

    VersionExpressionLimits limits;
    limits.max_bytes = 3;
    expect_error(package, "2.4 ", "cps-limit", limits);
    limits = {};
    limits.max_nodes = 2;
    expect_error(package, "2.4 || 2.3", "cps-limit", limits);
    limits.max_nodes = 3;
    expect_match(package, "2.4 || 2.3", true, limits);
    limits = {};
    limits.max_depth = 1;
    expect_match(package, "(2.4)", true, limits);
    expect_error(package, "((2.4))", "cps-limit", limits);
    limits.max_depth = 1000;
    const std::string deep = std::string(65, '(') + "2.4" + std::string(65, ')');
    expect_error(package, deep, "cps-limit", limits);

    package.version_schema = "custom";
    package.version = "release-blue";
    package.compat_version.clear();
    expect_match(package, "== release-blue", true);
    expect_match(package, "!= release-red", true);
    expect_error(package, "release-blue", "unsupported-version-schema");
    expect_error(package, ">= release-blue", "unsupported-version-schema");

    package.version.clear();
    expect_match(package, "", true);
    expect_match(package, "2.4", false);
    expect_match(package, "== 2.4", false);
    expect_match(package, "!= 2.4", true);
    expect_match(package, ">= 2.4", false);

    return EXIT_SUCCESS;
}
