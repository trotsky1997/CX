// SPDX-License-Identifier: Apache-2.0
#include "cx/async/loop.hpp"
#include "cx/async/task.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <coroutine>
#include <functional>
#include <memory>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
using cx::async::EventLoop;
using cx::async::LoopError;
using cx::async::Task;
struct Completion {
    int calls = 0;
    bool success = false;
    LoopError error = LoopError::stopped;
    std::thread::id thread{};
};
Task<void> sleep(EventLoop& loop, std::stop_token token, Completion& completion,
                 EventLoop::duration delay = 24h) {
    auto result = co_await loop.sleep_for(delay, token);
    ++completion.calls;
    completion.success = bool(result);
    if (!result) completion.error = result.error();
    completion.thread = std::this_thread::get_id();
}
Task<void> sleep_in_state(std::shared_ptr<cx::async::detail::LoopState> state,
                          EventLoop::time_point deadline, std::stop_token token,
                          Completion& completion) {
    auto result = co_await EventLoop::SleepAwaiter(state, deadline, token);
    ++completion.calls;
    completion.success = bool(result);
    if (!result) completion.error = result.error();
}
void requested_token_never_schedules() {
    EventLoop loop({.max_ready_jobs = 0, .max_timers = 0});
    std::stop_source source;
    source.request_stop();
    Completion completion;
    auto task = sleep(loop, source.get_token(), completion);
    task.start();
    assert(task.done()); task.result();
    assert(completion.calls == 1 && !completion.success && completion.error == LoopError::cancelled);
    assert(loop.stats().pending_timers == 0);
}
void cancellation_uses_consumer_and_internal_queue() {
    EventLoop loop({.max_ready_jobs = 0, .max_timers = 1});
    std::stop_source source;
    Completion completion;
    auto task = sleep(loop, source.get_token(), completion);
    task.start();
    assert(!task.done() && loop.stats().pending_timers == 1);
    std::thread requester([&] { source.request_stop(); });
    requester.join();
    assert(!task.done() && completion.calls == 0 && loop.stats().pending_timers == 0);
    auto step = loop.poll_one();
    assert(step && *step && task.done()); task.result();
    assert(completion.calls == 1 && completion.error == LoopError::cancelled);
    assert(completion.thread == std::this_thread::get_id());
    auto idle = loop.poll_one(); assert(idle && !*idle);
}
void destroy_after_cancellation_is_queued() {
    EventLoop loop;
    std::stop_source source;
    Completion completion;
    {
        auto task = sleep(loop, source.get_token(), completion);
        task.start();
        source.request_stop();
        assert(!task.done());
    }
    auto drained = loop.run_until_idle();
    assert(drained && completion.calls == 0 && loop.stats().pending_timers == 0);
}
void destroy_before_token_request() {
    EventLoop loop;
    std::stop_source source;
    Completion completion;
    {
        auto task = sleep(loop, source.get_token(), completion);
        task.start();
    }
    assert(loop.stats().pending_timers == 0);
    source.request_stop();
    auto drained = loop.run_until_idle();
    assert(drained && *drained == 0 && completion.calls == 0);
}
void detached_dispatch_still_owns_gate(bool cancel) {
    auto state = std::make_shared<cx::async::detail::LoopState>(cx::async::LoopConfig{});
    std::stop_source source;
    Completion completion;
    std::function<void()> dispatch;
    {
        const auto deadline = cancel ? EventLoop::time_point::max() : EventLoop::time_point::min();
        auto task = sleep_in_state(state, deadline, source.get_token(), completion);
        task.start();
        if (cancel) source.request_stop();
        dispatch = cx::async::detail::acquire_next_task(*state, false);
        assert(dispatch && !task.done());
    }
    // This dispatch has already left the loop queues. It must observe the
    // frame owner's closed gate rather than resume a captured stale handle.
    dispatch();
    assert(completion.calls == 0 && state->timer_heap.empty());
}
void timer_and_cancel_dispatch_consume_once() {
    auto state = std::make_shared<cx::async::detail::LoopState>(cx::async::LoopConfig{});
    std::stop_source source;
    Completion completion;
    auto task = sleep_in_state(state, EventLoop::time_point::min(), source.get_token(), completion);
    task.start();
    auto timer = cx::async::detail::acquire_next_task(*state, false);
    assert(timer);
    source.request_stop();
    auto cancellation = cx::async::detail::acquire_next_task(*state, false);
    assert(cancellation);
    timer();
    assert(task.done()); task.result();
    cancellation();
    assert(completion.calls == 1 && completion.error == LoopError::cancelled);
}
void registered_awaiter_can_move() {
    auto state = std::make_shared<cx::async::detail::LoopState>(cx::async::LoopConfig{});
    std::stop_source source;
    EventLoop::SleepAwaiter original(state, EventLoop::time_point::max(), source.get_token());
    assert(!original.await_ready());
    assert(original.await_suspend(std::noop_coroutine()));
    EventLoop::SleepAwaiter moved(std::move(original));
    source.request_stop();
    auto dispatch = cx::async::detail::acquire_next_task(*state, false);
    assert(dispatch); dispatch();
    auto result = moved.await_resume();
    assert(!result && result.error() == LoopError::cancelled && state->timer_heap.empty());
}
void normal_timer_unregisters_cancellation() {
    EventLoop loop;
    std::stop_source source;
    Completion completion;
    auto task = sleep(loop, source.get_token(), completion, 0ns);
    task.start();
    auto step = loop.poll_one(); assert(step && *step);
    assert(task.done()); task.result();
    source.request_stop();
    auto drained = loop.run_until_idle();
    assert(drained && *drained == 0 && completion.calls == 1 && completion.success);
}
void request_during_registration() {
    for (int iteration = 0; iteration < 32; ++iteration) {
        EventLoop loop;
        std::stop_source source;
        Completion completion;
        auto task = sleep(loop, source.get_token(), completion);
        std::atomic<bool> begin{false};
        std::thread requester([&] {
            begin.wait(false);
            source.request_stop();
        });
        begin.store(true); begin.notify_one();
        task.start();
        requester.join();
        auto drained = loop.run_until_idle(); assert(drained);
        assert(task.done()); task.result();
        assert(completion.calls == 1 && completion.error == LoopError::cancelled);
    }
}
}
int main() {
    requested_token_never_schedules();
    cancellation_uses_consumer_and_internal_queue();
    destroy_after_cancellation_is_queued();
    destroy_before_token_request();
    detached_dispatch_still_owns_gate(false);
    detached_dispatch_still_owns_gate(true);
    timer_and_cancel_dispatch_consume_once();
    registered_awaiter_can_move();
    normal_timer_unregisters_cancellation();
    request_during_registration();
}
