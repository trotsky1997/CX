// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <string>

namespace cx::test {

// Serialize a run as JUnit XML. Suites and cases retain first-seen order.
// Invalid UTF-8 bytes and characters forbidden by XML 1.0 are replaced
// with U+FFFD. Durations are expressed in seconds.
[[nodiscard]] std::string format_junit_report(const RunResult& result);

} // namespace cx::test
