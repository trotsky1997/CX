// SPDX-License-Identifier: Apache-2.0
#include <cx/test/logging.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx::test {
namespace {
using logging::Field;
using logging::FieldValue;

Field text_field(std::string name, std::string_view value) {
    return {std::move(name), std::string(value)};
}
Field unsigned_field(std::string name, std::uint64_t value) {
    return {std::move(name), value};
}
Field bool_field(std::string name, bool value) {
    return {std::move(name), value};
}

logging::Source source_of(const SourceLocation& source) {
    return {source.file, source.function, source.line, source.column};
}

void record_emit(logging::Logger& logger, logging::Level level,
                 std::string_view category, std::string_view message,
                 std::vector<Field> fields, const SourceLocation& source,
                 LoggingReport& report) {
    logging::Event event;
    event.level = level;
    event.category = std::string(category);
    event.message = std::string(message);
    event.fields = std::move(fields);
    event.source = source_of(source);
    auto result = logger.emit(std::move(event));
    if (!result) {
        report.failures.push_back(result.error());
        return;
    }
    if (result->accepted) ++report.emitted;
    for (const auto& failure : result->failures) report.failures.push_back(failure);
}

std::string_view status_name(Status status) noexcept {
    switch (status) {
    case Status::passed: return "passed";
    case Status::failed: return "failed";
    case Status::skipped: return "skipped";
    }
    return "unknown";
}

std::string_view phase_name(Phase phase) noexcept {
    switch (phase) {
    case Phase::construction: return "construction";
    case Phase::setup: return "setup";
    case Phase::body: return "body";
    case Phase::teardown: return "teardown";
    }
    return "unknown";
}

void append_failure(LoggingReport& report, const logging::Error& error) {
    report.failures.push_back(error);
}
} // namespace

LoggingReport log_test_result(logging::Logger& logger, const TestResult& result) {
    LoggingReport report;
    const auto repetition = static_cast<std::uint64_t>(result.repetition);
    record_emit(logger, result.status == Status::failed ? logging::Level::error : logging::Level::info,
                "cx.test.case", "test case completed",
                {text_field("case_id", result.info.id),
                 text_field("suite", result.info.suite),
                 text_field("name", result.info.name),
                 unsigned_field("repetition", repetition),
                 unsigned_field("elapsed_ns", result.elapsed_ns),
                 text_field("outcome", status_name(result.status))},
                result.info.source, report);

    for (const auto& event : result.events) {
        const bool failed_assertion = event.kind == EventKind::assertion && !event.passed;
        const bool skipped = event.kind == EventKind::skip;
        const bool exception = event.kind == EventKind::exception;
        if (!failed_assertion && !skipped && !exception) continue;

        auto level = skipped ? logging::Level::warn : logging::Level::error;
        std::string_view category = skipped ? "cx.test.skip" : "cx.test.assertion";
        std::string_view outcome = skipped ? "skipped" : "failed";
        std::vector<Field> fields{
            text_field("case_id", result.info.id),
            text_field("suite", result.info.suite),
            text_field("name", result.info.name),
            unsigned_field("repetition", repetition),
            text_field("phase", phase_name(event.phase)),
            text_field("outcome", outcome),
            bool_field("fatal", event.fatal)
        };
        if (!event.expression.empty()) fields.push_back(text_field("expression", event.expression));
        if (!event.message.empty()) fields.push_back(text_field("message", event.message));
        record_emit(logger, level, category, event.message.empty() ? outcome : event.message,
                    std::move(fields), event.source, report);
    }
    return report;
}

LoggingReport log_run_result(logging::Logger& logger, const RunResult& result) {
    LoggingReport report;
    record_emit(logger, result.ok() ? logging::Level::info : logging::Level::error,
                "cx.test.run", "test run completed",
                {unsigned_field("selected", static_cast<std::uint64_t>(result.selected)),
                 unsigned_field("repeat", static_cast<std::uint64_t>(result.repeat)),
                 unsigned_field("passed", static_cast<std::uint64_t>(result.passed)),
                 unsigned_field("failed", static_cast<std::uint64_t>(result.failed)),
                 unsigned_field("skipped", static_cast<std::uint64_t>(result.skipped)),
                 unsigned_field("elapsed_ns", result.elapsed_ns),
                 bool_field("ok", result.ok()),
                 bool_field("cancelled", result.cancelled),
                 unsigned_field("exit_code", static_cast<std::uint64_t>(result.exit_code())),
                 unsigned_field("registration_issue_count", static_cast<std::uint64_t>(result.registration_issues.size()))},
                {}, report);

    for (const auto& test : result.tests) {
        auto one = log_test_result(logger, test);
        report.emitted += one.emitted;
        for (const auto& failure : one.failures) append_failure(report, failure);
    }
    for (const auto& issue : result.registration_issues) {
        record_emit(logger, logging::Level::error, "cx.test.registration",
                    issue.message.empty() ? "test registration issue" : issue.message,
                    {text_field("case_id", issue.info.id),
                     text_field("suite", issue.info.suite),
                     text_field("name", issue.info.name),
                     text_field("message", issue.message)},
                    issue.info.source, report);
    }
    if (!result.error.empty()) {
        record_emit(logger, logging::Level::error, "cx.test.run.error", result.error,
                    {text_field("message", result.error)}, {}, report);
    }
    return report;
}

} // namespace cx::test
