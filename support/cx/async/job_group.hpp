#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include "../core/result.hpp"
#include "executor.hpp"
#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stop_token>
#include <type_traits>
#include <utility>
#endif

namespace cx::async {

enum class JobGroupError {
    zero_capacity,
    closed,
    full,
    executor_closed,
    executor_full,
    startup_failure,
    submission_failure,
    self_join
};

namespace detail {

struct JobGroupState {
    explicit JobGroupState(std::size_t capacity) noexcept : max_jobs(capacity) {}

    const std::size_t max_jobs;
    std::mutex mutex;
    std::condition_variable drained;
    std::size_t active_jobs{0};
    bool closed{false};
    std::stop_source stop_source;
};

struct JobCompletionGuard {
    std::shared_ptr<JobGroupState> state;

    void dismiss() noexcept { state.reset(); }

    ~JobCompletionGuard() {
        if (!state) return;
        {
            std::lock_guard lock(state->mutex);
            --state->active_jobs;
        }
        state->drained.notify_all();
    }
};

struct ActiveGroupScope {
    const JobGroupState* state;
    ActiveGroupScope* prev;
    static inline thread_local ActiveGroupScope* top = nullptr;

    explicit ActiveGroupScope(const JobGroupState* s) noexcept : state(s), prev(top) {
        top = this;
    }

    ~ActiveGroupScope() { top = prev; }

    ActiveGroupScope(const ActiveGroupScope&) = delete;
    ActiveGroupScope& operator=(const ActiveGroupScope&) = delete;

    [[nodiscard]] static bool is_active(const JobGroupState* s) noexcept {
        for (auto* cur = top; cur != nullptr; cur = cur->prev) {
            if (cur->state == s) return true;
        }
        return false;
    }
};

[[nodiscard]] constexpr JobGroupError map_executor_error(ExecutorError error) noexcept {
    switch (error) {
    case ExecutorError::closed:
        return JobGroupError::executor_closed;
    case ExecutorError::full:
        return JobGroupError::executor_full;
    default:
        return JobGroupError::submission_failure;
    }
}

} // namespace detail

template <class T>
class [[nodiscard]] Join {
    std::future<T> future_;

    explicit Join(std::future<T> future) noexcept : future_(std::move(future)) {}
    friend class JobGroup;

  public:
    Join() noexcept = default;
    Join(const Join&) = delete;
    Join& operator=(const Join&) = delete;
    Join(Join&&) noexcept = default;
    Join& operator=(Join&&) noexcept = default;
    ~Join() = default;

    [[nodiscard]] bool valid() const noexcept { return future_.valid(); }

    void wait() const {
        if (future_.valid()) future_.wait();
    }

    T get() {
        if (!future_.valid())
            throw std::future_error(std::future_errc::no_state);
        return future_.get();
    }
};

class JobGroup {
    Executor& executor_;
    std::shared_ptr<detail::JobGroupState> state_;

    // WorkScope must reject a callback's self-drain before contending
    // with an outside owner that is already waiting for this callback.
    friend class WorkScope;
    [[nodiscard]] bool in_callback_here() const noexcept {
        return detail::ActiveGroupScope::is_active(state_.get());
    }

    JobGroup(Executor& executor, std::shared_ptr<detail::JobGroupState> state) noexcept
        : executor_(executor), state_(std::move(state)) {}

  public:
    JobGroup(const JobGroup&) = delete;
    JobGroup& operator=(const JobGroup&) = delete;
    JobGroup(JobGroup&&) = delete;
    JobGroup& operator=(JobGroup&&) = delete;

    // Externally owned executor must outlive the JobGroup.
    [[nodiscard]] static cx::Result<std::unique_ptr<JobGroup>, JobGroupError>
    create(Executor& executor, std::size_t max_jobs) noexcept {
        if (max_jobs == 0) return std::unexpected(JobGroupError::zero_capacity);
        try {
            auto state = std::make_shared<detail::JobGroupState>(max_jobs);
            return std::unique_ptr<JobGroup>(new JobGroup(executor, std::move(state)));
        } catch (...) {
            return std::unexpected(JobGroupError::startup_failure);
        }
    }

    ~JobGroup() {
        // Lifetime contract: externally owned Executor must outlive JobGroup, and
        // destroy only outside this group's callbacks; use join() to observe self_join.
        request_stop();
        (void)join();
    }

    template <class F>
        requires(std::invocable<std::decay_t<F>&, std::stop_token> &&
                 std::constructible_from<std::decay_t<F>, F> &&
                 std::move_constructible<std::decay_t<F>>)
    [[nodiscard]] auto spawn(F&& function)
        -> cx::Result<Join<std::invoke_result_t<std::decay_t<F>&, std::stop_token>>,
                  JobGroupError> {
        using Fn = std::decay_t<F>;
        using R = std::invoke_result_t<Fn&, std::stop_token>;
        {
            std::lock_guard lock(state_->mutex);
            if (state_->closed) return std::unexpected(JobGroupError::closed);
            if (state_->active_jobs >= state_->max_jobs)
                return std::unexpected(JobGroupError::full);
            ++state_->active_jobs;
        }

        detail::JobCompletionGuard rollback{state_};
        try {
            std::promise<R> promise;
            auto future = promise.get_future();
            auto submitted = executor_.try_submit(
                [state = state_, promise = std::move(promise),
                 fn = Fn(std::forward<F>(function))](std::stop_token executor_token) mutable {
                    detail::JobCompletionGuard completion{state};
                    try {
                        detail::ActiveGroupScope active_scope(state.get());
                        auto local_fn = std::move(fn);
                        std::stop_source job_stop;
                        std::stop_callback exec_cb(executor_token, [&job_stop]() noexcept {
                            job_stop.request_stop();
                        });
                        std::stop_callback group_cb(state->stop_source.get_token(),
                                                    [&job_stop]() noexcept {
                                                        job_stop.request_stop();
                                                    });
                        if constexpr (std::is_void_v<R>) {
                            std::invoke(local_fn, job_stop.get_token());
                            promise.set_value();
                        } else {
                            promise.set_value(std::invoke(local_fn, job_stop.get_token()));
                        }
                    } catch (...) {
                        try {
                            promise.set_exception(std::current_exception());
                        } catch (...) {
                        }
                    }
                });
            if (!submitted)
                return std::unexpected(detail::map_executor_error(submitted.error()));
            rollback.dismiss();
            return Join<R>(std::move(future));
        } catch (...) {
            return std::unexpected(JobGroupError::submission_failure);
        }
    }

    void request_stop() noexcept { state_->stop_source.request_stop(); }

    // Must run outside worker callbacks to avoid pool starvation; joining from a
    // callback of this same group returns self_join without closing admission.
    [[nodiscard]] cx::Result<void, JobGroupError> join() {
        if (in_callback_here())
            return std::unexpected(JobGroupError::self_join);
        std::unique_lock lock(state_->mutex);
        state_->closed = true;
        state_->drained.wait(lock, [this] { return state_->active_jobs == 0; });
        return {};
    }
};

} // namespace cx::async
