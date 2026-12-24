// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/report.hpp>

#include <cstdio>

int main() {
    cx::test::Registry registry;
    const bool registered_pass = registry.add_function("installed", "arithmetic",
        [](cx::test::Context& context) {
            context.check(2 + 3 == 5, "2 + 3 == 5");
        });
    const bool registered_skip = registry.add_function("installed", "optional_resource",
        [](cx::test::Context& context) {
            context.skip("Optional resource is unavailable in this example");
        });
    if (!registered_pass || !registered_skip || !registry.issues().empty()) {
        std::fputs("Test registration failed\n", stderr);
        return 1;
    }

    cx::test::RunOptions options;
    options.repeat = 2;
    cx::test::Runner runner;
    const auto result = runner.run(registry, options);
    const auto report = cx::test::format_report(result, cx::test::ReportFormat::human);
    if (std::fputs(report.c_str(), stdout) == EOF) return 1;

    if (!result.ok() || result.passed != 2 || result.skipped != 2 ||
        result.failed != 0 || result.tests.size() != 4) return 1;
    return 0;
}
