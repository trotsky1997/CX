// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <string>

namespace cx::test {

// Returns an owning UTF-8 JSON Lines report. Each line is a complete JSON
// object terminated by '\n'. Test records and their events follow input order.
// Invalid UTF-8 bytes are replaced individually with U+FFFD. Captured output
// includes its original bytes and truncation flags, as in the JSON report.
[[nodiscard]] std::string format_jsonl_report(const RunResult& result);

struct AggregateResult;
namespace detail {
// Aggregate metadata is emitted before the final run record.
[[nodiscard]] std::string format_aggregate_jsonl_report(const AggregateResult& result);
} // namespace detail

} // namespace cx::test
