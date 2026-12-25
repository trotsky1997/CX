// SPDX-License-Identifier: Apache-2.0
#include <cx/test/merge.hpp>

#include <limits>
#include <utility>

namespace cx::test {
namespace {

template<class T>
bool add_checked(T& total, T value) noexcept {
    if (value > (std::numeric_limits<T>::max)() - total) return false;
    total += value;
    return true;
}

void append_error(std::string& destination, std::string_view message) {
    if (message.empty()) return;
    if (!destination.empty()) destination += '\n';
    destination.append(message);
}

} // namespace

AggregateResult aggregate_runs(const std::vector<RunShard>& shards) {
    AggregateResult aggregate;
    aggregate.result.repeat = 0;
    aggregate.shard_labels.reserve(shards.size());
    aggregate.shard_ranges.reserve(shards.size());
    if (!shards.empty()) aggregate.result.seed = shards.front().result.seed;

    for (const auto& shard : shards) {
        aggregate.shard_labels.push_back(shard.label);
        const auto& source = shard.result;
        aggregate.shard_ranges.push_back({aggregate.result.tests.size(), source.tests.size(), source.seed, source.cancelled});
        if (aggregate.result.seed != source.seed) aggregate.result.seed.reset();

        if (!add_checked(aggregate.result.selected, source.selected))
            append_error(aggregate.result.error, "aggregate selected count overflow");
        if (!add_checked(aggregate.result.passed, source.passed))
            append_error(aggregate.result.error, "aggregate passed count overflow");
        if (!add_checked(aggregate.result.failed, source.failed))
            append_error(aggregate.result.error, "aggregate failed count overflow");
        if (!add_checked(aggregate.result.skipped, source.skipped))
            append_error(aggregate.result.error, "aggregate skipped count overflow");
        if (!add_checked(aggregate.result.repeat, source.repeat))
            append_error(aggregate.result.error, "aggregate repeat count overflow");
        if (!add_checked(aggregate.result.elapsed_ns, source.elapsed_ns))
            append_error(aggregate.result.error, "aggregate elapsed time overflow");

        aggregate.result.tests.insert(aggregate.result.tests.end(),
                                      source.tests.begin(), source.tests.end());
        aggregate.result.registration_issues.insert(aggregate.result.registration_issues.end(),
            source.registration_issues.begin(), source.registration_issues.end());
        // Canonical Runner cancellation is already represented by the
        // aggregate flag. Do not turn duplicate shard cancellation messages
        // into an independent synthetic run error.
        if (!source.error.empty() && !(source.cancelled && source.error == "test run cancelled"))
            append_error(aggregate.result.error, source.error);
        aggregate.result.cancelled = aggregate.result.cancelled || source.cancelled;
    }
    if (aggregate.result.cancelled) {
        if (aggregate.result.error.empty()) aggregate.result.error = "test run cancelled";
        else if (aggregate.result.error == "test run cancelled")
            // This spelling came from an independently failing, noncancelled
            // shard. Keep it distinct from the actual cancellation flag.
            aggregate.result.error = "aggregate shard error: test run cancelled";
    }
    return aggregate;
}

} // namespace cx::test
