#pragma once
// SPDX-License-Identifier: Apache-2.0

#include "loop.hpp"
#include "task.hpp"

#ifndef CX_ASYNC_BUILDING_MODULE
#include <chrono>
#include <optional>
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

class WhenAnyCancelled final : public std::system_error {
public:
    WhenAnyCancelled()
        : std::system_error(std::make_error_code(std::errc::operation_canceled)) {}
};

class WhenAnyLoopError final : public std::runtime_error {
public:
    explicit WhenAnyLoopError(LoopError error)
        : std::runtime_error("cx::async::when_any could not drive the event loop"),
          error_(error) {}

    [[nodiscard]] LoopError error() const noexcept { return error_; }

private:
    LoopError error_;
};

template <typename T>
struct WhenAnyResult {
    std::size_t index;
    T value;
};

template <>
struct WhenAnyResult<void> {
    std::size_t index;
};

/**
 * Start a collection of lazy tasks and return the first completed task.
 *
 * The collection is passed by value and owns every coroutine frame. Tasks must
 * be valid and unstarted. All tasks are started before completion is observed.
 * If multiple tasks are complete at the same observation point, the lowest
 * input index wins. The winner's result is moved into WhenAnyResult; its
 * exception is rethrown. Destroying the collection cancels the remaining
 * frames, so their awaiters must safely abandon pending resumptions when their
 * owning frame is destroyed.
 *
 * This is a synchronous cooperative entry point. Call it outside a loop
 * callback, on the thread that consumes the loop. The loop must outlive the
 * call, and no other thread may resume or destroy the supplied tasks. Loop
 * callbacks may run while waiting. Cancellation is checked between loop steps.
 * An empty collection returns immediately with std::nullopt.
 */
template <typename T>
[[nodiscard]] auto when_any(EventLoop& loop, std::vector<Task<T>> tasks,
                            std::stop_token token = {},
                            std::size_t max_tasks = 1024)
    -> std::optional<WhenAnyResult<T>> {
    if (tasks.size() > max_tasks) {
        throw std::length_error("cx::async::when_any task limit exceeded");
    }
    for (const auto& task : tasks) {
        if (!task.valid() || task.started() || task.done()) {
            throw std::logic_error("cx::async::when_any requires valid unstarted tasks");
        }
    }
    if (tasks.empty()) return std::nullopt;
    if (token.stop_requested()) throw WhenAnyCancelled{};

    for (auto& task : tasks) {
        if (token.stop_requested()) throw WhenAnyCancelled{};
        task.start();
    }

    while (true) {
        // A single loop step may make one or more tasks ready. Scanning in
        // input order gives a stable tie break independent of container moves.
        for (std::size_t i = 0; i < tasks.size(); ++i) {
            if (tasks[i].done()) {
                if constexpr (std::is_void_v<T>) {
                    tasks[i].result();
                    return WhenAnyResult<void>{i};
                } else {
                    return WhenAnyResult<T>{i, std::move(tasks[i]).result()};
                }
            }
        }

        if (token.stop_requested()) throw WhenAnyCancelled{};
        auto step = loop.poll_one();
        if (!step) throw WhenAnyLoopError(step.error());
        if (!*step) {
            if (loop.stopped()) throw WhenAnyLoopError(LoopError::stopped);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

} // namespace cx::async
