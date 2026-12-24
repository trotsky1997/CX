#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include "../core/result.hpp"
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
#endif

namespace cx::async {

enum class ExecutorError { zero_workers, zero_capacity, closed, full, startup_failure, submission_failure, self_join };

class Executor {
    using Job = std::function<void(std::stop_token)>;
    const std::size_t capacity_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Job> queue_;
    std::vector<std::jthread> workers_;
    std::stop_source stop_source_;
    bool closed_{false};

    explicit Executor(std::size_t capacity) : capacity_(capacity) {}
    void worker_loop() {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock, [this] { return closed_ || !queue_.empty(); });
                if (queue_.empty()) return;
                job = std::move(queue_.front());
                queue_.pop_front();
            }
            job(stop_source_.get_token());
        }
    }

  public:
    Executor(const Executor&) = delete;
    Executor& operator=(const Executor&) = delete;

    [[nodiscard]] static cx::Result<std::unique_ptr<Executor>, ExecutorError>
    create(std::size_t worker_count, std::size_t queue_capacity) noexcept {
        if (worker_count == 0) return std::unexpected(ExecutorError::zero_workers);
        if (queue_capacity == 0) return std::unexpected(ExecutorError::zero_capacity);
        std::unique_ptr<Executor> executor;
        try {
            executor.reset(new Executor(queue_capacity));
            executor->workers_.reserve(worker_count);
            for (std::size_t i = 0; i < worker_count; ++i)
                executor->workers_.emplace_back([ptr = executor.get()] { ptr->worker_loop(); });
        } catch (...) {
            if (executor) {
                { std::lock_guard lock(executor->mutex_); executor->closed_ = true; }
                executor->changed_.notify_all();
                executor->workers_.clear(); // jthread destructors join started workers
            }
            return std::unexpected(ExecutorError::startup_failure);
        }
        return executor;
    }

    ~Executor() {
        // Lifetime contract: destroy only from a non-worker thread; use shutdown() to observe self_join.
        (void)shutdown();
    }

    template<class F>
        requires std::invocable<std::decay_t<F>&, std::stop_token>
    [[nodiscard]] auto try_submit(F&& function)
        -> cx::Result<std::future<std::invoke_result_t<std::decay_t<F>&, std::stop_token>>, ExecutorError> {
        using Fn = std::decay_t<F>;
        using R = std::invoke_result_t<Fn&, std::stop_token>;
        try {
            auto task = std::make_shared<std::packaged_task<R(std::stop_token)>>(Fn(std::forward<F>(function)));
            auto future = task->get_future();
            Job job = [task = std::move(task)](std::stop_token token) { (*task)(token); };
            {
                std::lock_guard lock(mutex_);
                if (closed_) return std::unexpected(ExecutorError::closed);
                if (queue_.size() >= capacity_) return std::unexpected(ExecutorError::full);
                queue_.push_back(std::move(job));
            }
            changed_.notify_one();
            return std::move(future);
        } catch (...) {
            return std::unexpected(ExecutorError::submission_failure);
        }
    }

    void request_stop() noexcept { stop_source_.request_stop(); }

    [[nodiscard]] cx::Result<void, ExecutorError> shutdown() {
        for (const auto& worker : workers_)
            if (worker.get_id() == std::this_thread::get_id())
                return std::unexpected(ExecutorError::self_join);
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
        }
        changed_.notify_all();
        for (auto& worker : workers_)
            if (worker.joinable()) worker.join();
        workers_.clear();
        return {};
    }
};

} // namespace cx::async
