#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "loop.hpp"
#include "task.hpp"

#ifndef CX_ASYNC_BUILDING_MODULE
#include <chrono>
#include <optional>
#include <expected>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#endif

namespace cx::async {

enum class TimeoutError {
    timed_out,
    cancelled,
};

class TimeoutLoopError final : public std::runtime_error {
public:
    explicit TimeoutLoopError(LoopError error)
        : std::runtime_error("cx::async::with_timeout could not drive the event loop"),
          error_(error) {}

    [[nodiscard]] LoopError error() const noexcept { return error_; }

private:
    LoopError error_;
};

/**
 * Start and synchronously join a lazy task until a steady-clock deadline.
 * The task is owned by this call and its frame is destroyed on every exit.
 * A stop request takes precedence over an expired deadline at each check.
 *
 * Call outside an event-loop callback on the loop's consumer thread. The loop
 * must outlive the call. Driving it can execute unrelated callbacks. Deadline
 * and stop checks occur between synchronous task or loop steps, so a step that
 * blocks cannot be interrupted. Completion is accepted only if observed before
 * the deadline and without a stop request.
 *
 * Suspended awaiters must abandon pending resumptions when their frame is
 * destroyed. EventLoop sleep awaiters support this lifetime contract. Other
 * awaiters must provide equivalent protection. No other thread may resume or
 * destroy the task concurrently.
 *
 * Task exceptions and callback exceptions propagate. Loop failures throw
 * TimeoutLoopError. Timeout and stop return an explicit error. Void tasks
 * return expected<void, TimeoutError>; other results are moved into expected.
 */
template <typename T>
[[nodiscard]] std::expected<T, TimeoutError> with_deadline(
    EventLoop& loop, Task<T> task, std::chrono::steady_clock::time_point deadline,
    std::stop_token token = {}) {
    using clock = std::chrono::steady_clock;
    if (!task.valid() || task.started() || task.done()) {
        throw std::logic_error("cx::async::with_deadline requires an unstarted task");
    }

    auto interrupted = [&]() -> std::optional<TimeoutError> {
        if (token.stop_requested()) return TimeoutError::cancelled;
        if (clock::now() >= deadline) return TimeoutError::timed_out;
        return std::nullopt;
    };

    if (auto error = interrupted()) return std::unexpected(*error);
    task.start();

    while (true) {
        if (auto error = interrupted()) return std::unexpected(*error);
        if (task.done()) break;

        auto step = loop.poll_one();
        if (!step) throw TimeoutLoopError(step.error());
        if (!*step) {
            if (loop.stopped()) throw TimeoutLoopError(LoopError::stopped);
            // Bound idle waiting so stop requests remain observable even when
            // the loop has no pending jobs or timers.
            const auto now = clock::now();
            if (now < deadline) {
                constexpr auto interval = std::chrono::milliseconds(1);
                if (deadline - now > interval) {
                    std::this_thread::sleep_for(interval);
                } else {
                    std::this_thread::sleep_until(deadline);
                }
            }
        }
    }

    if constexpr (std::is_void_v<T>) {
        task.result();
        return {};
    } else {
        return std::expected<T, TimeoutError>(std::in_place, std::move(task).result());
    }
}

/** Join a task with a timeout measured from entry to this function. */
template <typename T, typename Rep, typename Period>
[[nodiscard]] std::expected<T, TimeoutError> with_timeout(
    EventLoop& loop, Task<T> task, std::chrono::duration<Rep, Period> timeout,
    std::stop_token token = {}) {
    const auto deadline = detail::deadline_after(timeout);
    return with_deadline(loop, std::move(task), deadline, token);
}

} // namespace cx::async
