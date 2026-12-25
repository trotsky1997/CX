// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/report.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace cx::test {

// A shard owns one complete run result. Labels are kept in input order and are
// deliberately not used to rewrite test ids or coalesce duplicate tests.
struct RunShard {
    std::string label;
    RunResult result;
};

// Aggregate reports retain shard boundaries as metadata while also exposing a
// conventional RunResult for the existing human, JSON, and JUnit formatters.
struct ShardRange {
    std::size_t test_begin = 0, test_count = 0;
    std::optional<std::uint64_t> seed;
    bool cancelled = false;
};

struct AggregateResult {
    RunResult result;
    std::vector<std::string> shard_labels;
    std::vector<ShardRange> shard_ranges;

    // JUnit display names include the shard ordinal to keep duplicate local
    // identities distinct, without modifying the raw result.
    [[nodiscard]] std::string format(ReportFormat format) const;
};

// Appends each shard's tests and registration issues in shard order. Counts,
// elapsed time, and selected/repeat totals are added with overflow detection.
// On overflow, result.error is set and the representable partial aggregate is
// retained. Existing shard errors and cancellation are also preserved.
[[nodiscard]] AggregateResult aggregate_runs(const std::vector<RunShard>& shards);

} // namespace cx::test
