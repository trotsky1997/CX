#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include "../core/result.hpp"
#include "job_group.hpp"
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <vector>
#endif

namespace cx::async {

enum class WorkScopeError {
    zero_capacity,
    closed,
    full,
    executor_closed,
    executor_full,
    startup_failure,
    submission_failure,
    self_join
};

struct WorkOutcome {
    std::size_t index{};
    std::exception_ptr failure{};

    [[nodiscard]] bool succeeded() const noexcept { return !failure; }
};

// A bounded collection of explicitly submitted jobs. The Executor is borrowed
// and must outlive this scope. Destruction requests cancellation and joins all
// accepted jobs, so no submitted callback remains running after destruction.
class WorkScope {
public:
    using Job = std::function<void(std::stop_token)>;

    WorkScope(const WorkScope&) = delete;
    WorkScope& operator=(const WorkScope&) = delete;
    WorkScope(WorkScope&&) = delete;
    WorkScope& operator=(WorkScope&&) = delete;
    ~WorkScope();

    [[nodiscard]] static cx::Result<std::unique_ptr<WorkScope>, WorkScopeError>
    create(Executor& executor, std::size_t capacity) noexcept;

    // Accepted jobs receive a scope-owned cancellation token. Indices increase
    // in submission order and outcomes are returned in that same order.
    [[nodiscard]] cx::Result<std::size_t, WorkScopeError> submit(Job job);
    void request_stop() noexcept;
    [[nodiscard]] cx::Result<std::vector<WorkOutcome>, WorkScopeError> drain();

private:
    struct Entry {
        std::size_t index;
        Join<void> join;
    };

    explicit WorkScope(std::unique_ptr<JobGroup> group) noexcept;
    static WorkScopeError map_error(JobGroupError error) noexcept;

    std::unique_ptr<JobGroup> group_;
    std::mutex mutex_;
    std::vector<Entry> entries_;
    std::size_t next_index_{0};
    bool drained_{false};
};

} // namespace cx::async
