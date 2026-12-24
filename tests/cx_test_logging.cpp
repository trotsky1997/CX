// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/logger.hpp>
#include <cx/logging/sinks.hpp>
#include <cx/test/logging.hpp>
#include <cx/test/unit.hpp>

#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cx::test::tests {
namespace {
const logging::Field* find_field(const logging::Event& event, std::string_view name) {
    for (const auto& field : event.fields) if (field.name == name) return &field;
    return nullptr;
}

template<class T>
bool field_is(const logging::Event& event, std::string_view name, const T& expected) {
    const auto* field = find_field(event, name);
    if (!field) return false;
    const auto* value = std::get_if<T>(&field->value);
    return value && *value == expected;
}

void passing_case(Context&) {}
void failing_case(Context& context) {
    context.check(false, "false", SourceLocation{"cx_test_logging.cpp", "failing_case", 31, 1}, "intentional failure");
}
void skipped_case(Context& context) {
    context.skip("intentional skip", SourceLocation{"cx_test_logging.cpp", "skipped_case", 35, 1});
}
} // namespace

void cx_test_logging_tests() {
    Registry registry;
    assert(registry.add_function("logging", "pass", passing_case));
    assert(registry.add_function("logging", "fail", failing_case));
    assert(registry.add_function("logging", "skip", skipped_case));

    RunOptions options;
    options.repeat = 2;
    const RunResult run = Runner{}.run(registry, options);
    assert(run.tests.size() == 6);
    assert(run.failed == 2 && run.skipped == 2 && run.passed == 2);

    auto memory = std::make_shared<logging::MemorySink>(64);
    logging::Logger logger(logging::Level::trace);
    assert(logger.add_sink(memory));
    const auto report = log_run_result(logger, run);
    assert(report.ok());
    assert(report.emitted == 1 + run.tests.size() + 4);

    const auto events = memory->snapshot();
    assert(events.size() == report.emitted);
    assert(events.front().category == "cx.test.run");
    assert(field_is<std::uint64_t>(events.front(), "passed", 2));

    std::size_t cases = 0, failures = 0, skips = 0;
    for (const auto& event : events) {
        if (event.category == "cx.test.case") {
            ++cases;
            assert(find_field(event, "case_id"));
            assert(find_field(event, "suite"));
            assert(find_field(event, "name"));
            assert(find_field(event, "repetition"));
            assert(find_field(event, "elapsed_ns"));
            assert(find_field(event, "outcome"));
        } else if (event.category == "cx.test.assertion") {
            ++failures;
            assert(!event.source.file.empty() && event.source.line != 0);
        } else if (event.category == "cx.test.skip") {
            ++skips;
        }
    }
    assert(cases == 6 && failures == 2 && skips == 2);
    assert(run.failed == 2 && run.skipped == 2); // Logging did not alter test outcomes.
}
} // namespace cx::test::tests
