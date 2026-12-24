// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/async/loop.hpp>
#include <cx/async/task.hpp>
#include <cx/test/unit.hpp>

#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>

namespace cx::test {

struct AsyncOptions {
    std::chrono::milliseconds timeout{1000};
    std::size_t max_callbacks = 1024;
    cx::async::LoopConfig loop_config{};
};

namespace async_detail {

// Runs before the task is destroyed, including during exception unwinding.
struct StopOnExit {
    std::stop_source& stop;
    cx::async::EventLoop& loop;

    ~StopOnExit() {
        stop.request_stop();
        loop.stop();
    }
};

} // namespace async_detail

// Invoke a factory with (EventLoop&, std::stop_token). The factory returns a
// lazy cx::async::Task<T>. Its result is checked for exceptions and discarded.
// The loop and task are owned here and driven on the calling thread. Timeout
// and callback limits are cooperative and cannot interrupt a running callback
// or coroutine that does not suspend.
//
// Returns the result of the recorded assertion. The factory remains alive
// throughout task execution, including when it is a coroutine lambda.
template<class Factory>
bool check_async(Context& context, Factory&& factory, AsyncOptions options = {},
                 SourceLocation source = SourceLocation::current()) {
    std::string failure;
    try {
        if (options.timeout <= std::chrono::milliseconds::zero() ||
            options.max_callbacks == 0) {
            failure = "async timeout and callback budget must be positive";
        } else {
            bool deadline_fired = false;
            cx::async::EventLoop loop(options.loop_config);
            std::stop_source stop;
            // A foreign thread may request cancellation. Only signal the
            // source and wake the loop here. Frame destruction stays on the
            // thread driving the loop.
            std::stop_callback external(context.stop_token(), [&]() noexcept {
                stop.request_stop();
                try {
                    (void)loop.post([] {});
                } catch (...) {
                    // The deadline also wakes a blocked consumer.
                }
            });

            const auto started = cx::async::EventLoop::clock::now();
            auto deadline = loop.schedule_after(options.timeout, [&] {
                deadline_fired = true;
            });
            if (stop.stop_requested()) {
                failure = "async task cancelled";
            } else if (!deadline) {
                failure = "cannot schedule async deadline: ";
                failure += cx::async::to_string(deadline.error());
            } else {
                auto task = std::invoke(std::forward<Factory>(factory), loop, stop.get_token());
                async_detail::StopOnExit cleanup{stop, loop};
                if (!task.valid()) {
                    failure = "async factory returned an empty task";
                } else {
                    auto expired = [&] {
                        return deadline_fired ||
                            std::chrono::duration<long double>(
                                cx::async::EventLoop::clock::now() - started) >=
                            std::chrono::duration<long double>(options.timeout);
                    };
                    task.start();
                    std::size_t callbacks = 0;
                    while (!task.done() && !stop.stop_requested() && !expired() &&
                           callbacks < options.max_callbacks) {
                        auto step = loop.run_one();
                        if (!step) {
                            failure = "async loop failed: ";
                            failure += cx::async::to_string(step.error());
                            break;
                        }
                        if (!*step) {
                            failure = "async loop stopped before task completion";
                            break;
                        }
                        ++callbacks;
                    }
                    if (stop.stop_requested()) {
                        failure = "async task cancelled";
                    } else if (failure.empty() && expired()) {
                        failure = "async task timed out";
                    } else if (failure.empty() && !task.done()) {
                        failure = "async callback budget exhausted";
                    } else if (failure.empty()) {
                        (void)loop.cancel(*deadline);
                        if constexpr (std::is_void_v<typename decltype(task)::value_type>) {
                            task.result();
                        } else {
                            (void)task.result();
                        }
                    }
                }
            }
        }
    } catch (const std::exception& error) {
        failure = std::string("async task or loop threw: ") + error.what();
    } catch (...) {
        failure = "async task or loop threw a non-standard exception";
    }
    return context.check(failure.empty(), "async task completed", std::move(source), failure);
}

} // namespace cx::test
