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

std::string AggregateResult::format(ReportFormat format) const {
    return format_report(result, format);
}

AggregateResult aggregate_runs(const std::vector<RunShard>& shards) {
    AggregateResult aggregate;
    aggregate.shard_labels.reserve(shards.size());

    for (const auto& shard : shards) {
        aggregate.shard_labels.push_back(shard.label);
        const auto& source = shard.result;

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
        if (!source.error.empty()) append_error(aggregate.result.error, source.error);
        aggregate.result.cancelled = aggregate.result.cancelled || source.cancelled;
        if (source.seed) aggregate.result.seed = source.seed;
    }
    return aggregate;
}

} // namespace cx::test
