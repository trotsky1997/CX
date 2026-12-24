// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <string>

namespace cx::test {

enum class ReportFormat { human, json, junit, tap, jsonl, junit_suites };

// Invalid UTF-8 bytes are replaced individually with U+FFFD. XML also replaces
// characters forbidden by XML 1.0 with U+FFFD. Reports preserve input order.
[[nodiscard]] std::string format_report(const RunResult& result, ReportFormat format);

} // namespace cx::test
