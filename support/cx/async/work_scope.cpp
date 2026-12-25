// SPDX-License-Identifier: Apache-2.0
#include "work_scope.hpp"

#include <utility>

namespace cx::async {

WorkScope::WorkScope(std::unique_ptr<JobGroup> group) noexcept
    : group_(std::move(group)) {}

WorkScope::~WorkScope() {
    request_stop();
    (void)drain();
}

cx::Result<std::unique_ptr<WorkScope>, WorkScopeError>
WorkScope::create(Executor& executor, std::size_t capacity) noexcept {
    auto group = JobGroup::create(executor, capacity);
    if (!group) return std::unexpected(map_error(group.error()));
    try {
        return std::unique_ptr<WorkScope>(new WorkScope(std::move(*group)));
    } catch (...) {
        return std::unexpected(WorkScopeError::startup_failure);
    }
}

WorkScopeError WorkScope::map_error(JobGroupError error) noexcept {
    switch (error) {
    case JobGroupError::zero_capacity: return WorkScopeError::zero_capacity;
    case JobGroupError::closed: return WorkScopeError::closed;
    case JobGroupError::full: return WorkScopeError::full;
    case JobGroupError::executor_closed: return WorkScopeError::executor_closed;
    case JobGroupError::executor_full: return WorkScopeError::executor_full;
    case JobGroupError::startup_failure: return WorkScopeError::startup_failure;
    case JobGroupError::self_join: return WorkScopeError::self_join;
    case JobGroupError::submission_failure: return WorkScopeError::submission_failure;
    }
    return WorkScopeError::submission_failure;
}

cx::Result<std::size_t, WorkScopeError> WorkScope::submit(Job job) {
    std::lock_guard lock(mutex_);
    if (draining_ || drained_) return std::unexpected(WorkScopeError::closed);
    if (!job) return std::unexpected(WorkScopeError::submission_failure);

    const auto index = next_index_;
    auto submitted = group_->spawn(
        [callback = std::move(job)](std::stop_token token) mutable {
            callback(token);
        });
    if (!submitted) return std::unexpected(map_error(submitted.error()));

    try {
        entries_.push_back(Entry{index, std::move(*submitted)});
    } catch (...) {
        // The job is already accepted by JobGroup. Keep its lifetime joined by
        // the group even if recording its outcome cannot be allocated.
        request_stop();
        return std::unexpected(WorkScopeError::submission_failure);
    }
    ++next_index_;
    return index;
}

void WorkScope::request_stop() noexcept {
    if (group_) group_->request_stop();
}

cx::Result<std::vector<WorkOutcome>, WorkScopeError> WorkScope::drain() {
    if (group_->in_callback_here())
        return std::unexpected(WorkScopeError::self_join);
    std::vector<WorkOutcome> outcomes;
    {
        std::lock_guard lock(mutex_);
        if (drained_) return outcomes;
        if (draining_) return std::unexpected(WorkScopeError::closed);
        // Reserve before closing admission or consuming any futures. An
        // allocation failure leaves a retryable scope and all owners intact.
        try {
            outcomes.reserve(entries_.size());
        } catch (...) {
            return std::unexpected(WorkScopeError::submission_failure);
        }
        draining_ = true;
    }

    // Never hold the scope mutex while joining callbacks: a callback may
    // attempt submit() or drain() and must observe closure/self_join rather
    // than wait on a lock held by its own outside joiner.
    auto joined = group_->join();
    std::lock_guard lock(mutex_);
    if (!joined) {
        draining_ = false;
        return std::unexpected(map_error(joined.error()));
    }
    for (auto& entry : entries_) {
        WorkOutcome outcome{entry.index, {}};
        try {
            entry.join.get();
        } catch (...) {
            outcome.failure = std::current_exception();
        }
        outcomes.push_back(std::move(outcome));
    }
    drained_ = true;
    draining_ = false;
    entries_.clear();
    return outcomes;
}

} // namespace cx::async
