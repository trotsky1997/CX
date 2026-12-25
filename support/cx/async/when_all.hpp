#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "loop.hpp"
#include "task.hpp"

#ifndef CX_ASYNC_BUILDING_MODULE
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <stop_token>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
#endif

namespace cx::async {

class WhenAllCancelled final : public std::system_error {
public:
    WhenAllCancelled() : std::system_error(std::make_error_code(std::errc::operation_canceled)) {}
};

class WhenAllLoopError final : public std::runtime_error {
public:
    explicit WhenAllLoopError(LoopError error)
        : std::runtime_error("cx::async::when_all could not drive the event loop"), error_(error) {}

    [[nodiscard]] LoopError error() const noexcept { return error_; }

private:
    LoopError error_;
};

/**
 * Start and join a collection of lazy tasks on the caller's event loop.
 *
 * The collection is passed by value and owns every coroutine frame. Tasks must
 * be unstarted and valid. Results are moved out in input order. For void tasks
 * the function returns void. An empty collection completes immediately.
 *
 * This is a synchronous, cooperative entry point. Call it outside a loop
 * callback, on the thread that will consume the loop. The loop must outlive the
 * call. It may execute unrelated callbacks while joining. No other thread may
 * concurrently resume or destroy the supplied tasks.
 *
 * Cancellation is observed between loop steps. On cancellation the aggregate
 * destroys its remaining frames and throws WhenAllCancelled. Awaiters used by
 * the tasks must safely abandon their pending resumptions when their owning
 * frame is destroyed. EventLoop's sleep awaiters provide this behavior. An
 * awaiter that publishes an unguarded coroutine handle requires its own
 * lifetime protection. A stop token may also be passed to individual tasks
 * when their own cooperative cancellation behavior is desired.
 *
 * All tasks are started before results are collected. Task exceptions are
 * reported after every task has completed, in input order. Loop errors,
 * cancellation and exceptions from loop callbacks unwind the aggregate and
 * destroy its owned tasks. The caller may set a smaller admission bound.
 */
template <typename T>
[[nodiscard]] auto when_all(EventLoop& loop, std::vector<Task<T>> tasks,
                            std::stop_token token = {}, std::size_t max_tasks = 1024) {
    if (tasks.size() > max_tasks) {
        throw std::length_error("cx::async::when_all task limit exceeded");
    }
    for (const auto& task : tasks) {
        if (!task.valid() || task.started() || task.done()) {
            throw std::logic_error("cx::async::when_all requires valid unstarted tasks");
        }
    }

    if (!tasks.empty() && token.stop_requested()) {
        throw WhenAllCancelled{};
    }
    for (auto& task : tasks) {
        if (token.stop_requested()) throw WhenAllCancelled{};
        task.start();
    }

    // Polling allows cancellation even when the loop has no work or timer.
    // Yield the CPU during idle periods without requiring queue capacity or
    // installing a callback that could outlive this call.
    while (true) {
        const bool complete = std::all_of(tasks.begin(), tasks.end(),
            [](const auto& task) { return task.done(); });
        if (complete) break;
        if (token.stop_requested()) throw WhenAllCancelled{};
        auto step = loop.poll_one();
        if (!step) throw WhenAllLoopError(step.error());
        if (!*step) {
            if (loop.stopped()) throw WhenAllLoopError(LoopError::stopped);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    // Inspect every task before moving any results, so a task failure is
    // reported in input order even if an earlier result has a throwing move.
    std::exception_ptr failure;
    for (auto& task : tasks) {
        try {
            if constexpr (std::is_void_v<T>) {
                task.result();
            } else {
                (void)task.result();
            }
        } catch (...) {
            if (!failure) failure = std::current_exception();
        }
    }
    if (failure) std::rethrow_exception(failure);

    if constexpr (!std::is_void_v<T>) {
        std::vector<T> results;
        results.reserve(tasks.size());
        for (auto& task : tasks) {
            results.emplace_back(std::move(task).result());
        }
        return results;
    }
}

} // namespace cx::async
