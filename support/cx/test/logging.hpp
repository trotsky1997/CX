// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/logging/logger.hpp>
#include <cx/test/unit.hpp>

#include <cstddef>
#include <vector>

namespace cx::test {

// Captures logger-level and sink-level delivery failures. A filtered event is
// not a failure; Logger reports it as a successful Delivery with accepted=false.
struct LoggingReport {
    std::size_t emitted = 0;
    std::vector<logging::Error> failures;

    [[nodiscard]] bool ok() const noexcept { return failures.empty(); }
};

// Emits one case event followed by diagnostic events for failed assertions,
// exceptions, and skips in their original order. The supplied Logger is borrowed.
[[nodiscard]] LoggingReport log_test_result(logging::Logger&, const TestResult&);

// Emits a run summary (including actual cancellation and exit code; error
// severity for any unsuccessful run), then every TestResult and registration issue in input
// order. Logger failures are collected without changing RunResult or TestResult.
[[nodiscard]] LoggingReport log_run_result(logging::Logger&, const RunResult&);

} // namespace cx::test
