// SPDX-License-Identifier: Apache-2.0
#include <cassert>
#include <chrono>
#include <expected>
#include <stop_token>
#include <vector>

import cx.core;
import cx.async;

namespace {

cx::async::Task<int> leaf_task() {
    co_return 21;
}

cx::async::Task<int> nested_task() {
    const int value = co_await leaf_task();
    co_return value * 2;
}

cx::async::Task<std::expected<void, cx::async::LoopError>> cancellable_sleep(
    cx::async::EventLoop& loop, std::stop_token token) {
    co_return co_await loop.sleep_for(std::chrono::hours(1), token);
}

} // namespace

int main() {
    // A child task is awaited and its value is propagated through its parent.
    auto nested = nested_task();
    assert(nested.valid());
    assert(!nested.done());
    nested.start();
    assert(nested.done());
    assert(nested.result() == 42);

    // Cancellation resumes the sleeping coroutine through the loop and reports
    // a typed LoopError rather than treating cancellation as successful sleep.
    cx::async::EventLoop cancellation_loop;
    std::stop_source stop_source;
    auto cancelled_sleep = cancellable_sleep(cancellation_loop, stop_source.get_token());
    cancelled_sleep.start();
    assert(!cancelled_sleep.done());
    assert(cancellation_loop.stats().pending_timers == 1);
    assert(stop_source.request_stop());
    auto cancellation_work = cancellation_loop.run_until_idle();
    assert(cancellation_work);
    assert(*cancellation_work == 1);
    assert(cancelled_sleep.done());
    const auto& cancellation_result = cancelled_sleep.result();
    assert(!cancellation_result);
    assert(cancellation_result.error() == cx::async::LoopError::cancelled);

    // A zero-delay timer is due immediately and is drained by run_until_idle.
    cx::async::EventLoop timer_loop;
    std::vector<int> order;
    auto ticket = timer_loop.schedule_after(std::chrono::milliseconds::zero(), [&] {
        order.push_back(7);
    });
    assert(ticket);
    assert(ticket->valid());
    assert(timer_loop.stats().pending_timers == 1);
    auto timer_work = timer_loop.run_until_idle();
    assert(timer_work);
    assert(*timer_work == 1);
    assert((order == std::vector<int>{7}));
    assert(timer_loop.stats().pending_timers == 0);

    // sleep_for(0) also resumes via the loop and returns a successful Result.
    cx::async::Task<std::expected<void, cx::async::LoopError>> immediate_sleep(
        cx::async::EventLoop& loop) {
        co_return co_await loop.sleep_for(std::chrono::milliseconds::zero());
    }
    auto sleeper = immediate_sleep(timer_loop);
    sleeper.start();
    assert(!sleeper.done());
    auto sleep_work = timer_loop.run_until_idle();
    assert(sleep_work);
    assert(*sleep_work == 1);
    assert(sleeper.done());
    assert(sleeper.result());

    return 0;
}
