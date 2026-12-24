#include "cx/async/cancel.hpp"
#include "cx/async/loop.hpp"
#include "cx/async/task.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <coroutine>
#include <expected>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
using cx::async::EventLoop;
using cx::async::LoopError;
using cx::async::Task;

Task<int> value_task(int value) {
    co_return value;
}

Task<int> borrow_child(Task<int>& child) {
    const int& result = co_await child;
    co_return result + 1;
}

Task<int> own_child() {
    co_return co_await value_task(41);
}

Task<void> void_child(int& value) {
    ++value;
    co_return;
}

Task<void> nested_void(int& value) {
    co_await void_child(value);
}

Task<void> throwing_child() {
    throw std::runtime_error("task failure");
    co_return;
}

Task<void> await_throwing_child() {
    co_await throwing_child();
}

Task<void> sleep_task(EventLoop& loop, std::stop_token token, int& resumed,
                      LoopError& outcome) {
    auto result = co_await loop.sleep_for(0ns, token);
    if (result) {
        ++resumed;
    } else {
        outcome = result.error();
    }
}

Task<void> cancellable_sleep(EventLoop& loop, std::stop_token token,
                             std::atomic<bool>& resumed, LoopError& outcome) {
    auto result = co_await loop.sleep_for(24h, token);
    if (result) {
        resumed.store(true, std::memory_order_release);
    } else {
        outcome = result.error();
    }
}

struct ManualAwaiter {
    std::coroutine_handle<>* suspended;
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> handle) const noexcept {
        *suspended = handle;
    }
    void await_resume() const noexcept {}
};

Task<void> pending_task(std::coroutine_handle<>& suspended,
                        std::atomic<int>& after_await) {
    co_await ManualAwaiter{&suspended};
    after_await.fetch_add(1, std::memory_order_relaxed);
}

void task_ownership_and_nesting() {
    auto child = value_task(40);
    auto parent = borrow_child(child);
    parent.start();
    assert(parent.done());
    assert(parent.result() == 41);
    assert(child.done());
    assert(child.result() == 40);

    auto owner = own_child();
    owner.start();
    assert(owner.done());
    assert(owner.result() == 41);

    int calls = 0;
    auto nested = nested_void(calls);
    nested.start();
    nested.result();
    assert(calls == 1);

    auto failure = await_throwing_child();
    failure.start();
    bool caught = false;
    try {
        failure.result();
    } catch (const std::runtime_error&) {
        caught = true;
    }
    assert(caught);
}

void stopped_token_sleep_returns_cancelled() {
    EventLoop loop;
    std::stop_source source;
    source.request_stop();
    int resumed = 0;
    LoopError outcome = LoopError::stopped;
    auto task = sleep_task(loop, source.get_token(), resumed, outcome);
    task.start();
    assert(task.done());
    assert(resumed == 0);
    assert(outcome == LoopError::cancelled);
}

void foreign_thread_cancellation_wakes_consumer() {
    EventLoop loop;
    std::stop_source source;
    std::atomic<bool> resumed{false};
    LoopError outcome = LoopError::stopped;
    auto task = cancellable_sleep(loop, source.get_token(), resumed, outcome);
    task.start();

    std::thread requester([&source] { source.request_stop(); });
    requester.join();
    const auto step = loop.run_one();
    assert(step && *step);
    assert(task.done());
    assert(outcome == LoopError::cancelled);
    assert(!resumed.load(std::memory_order_acquire));
}

void destroyed_suspended_frame_is_not_resumed() {
    EventLoop loop;
    std::coroutine_handle<> suspended{};
    std::atomic<int> after_await{0};
    {
        auto task = pending_task(suspended, after_await);
        task.start();
        assert(suspended);
        loop.stop();
    }
    if (suspended) {
        suspended.destroy();
        suspended = {};
    }
    assert(after_await.load(std::memory_order_relaxed) == 0);
    const auto result = loop.poll_one();
    assert(result && !*result);
}

} // namespace

int main() {
    task_ownership_and_nesting();
    stopped_token_sleep_returns_cancelled();
    foreign_thread_cancellation_wakes_consumer();
    destroyed_suspended_frame_is_not_resumed();
}
