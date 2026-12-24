#include "cx/gpui/async_view_updates.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <coroutine>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace {

struct SyncWaitState final {
    std::mutex mutex;
    std::condition_variable cv;
    bool finished{false};
    std::exception_ptr exception;

    void signal() noexcept {
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        cv.notify_one();
    }

    void wait() {
        std::unique_lock lock(mutex);
        cv.wait(lock, [&] { return finished; });
    }
};

template <class T>
struct SyncWaitTask final {
    struct promise_type {
        SyncWaitState* state{nullptr};
        std::optional<T> value;

        SyncWaitTask get_return_object() noexcept {
            return SyncWaitTask{std::coroutine_handle<promise_type>::from_promise(*this)};
        }

        std::suspend_always initial_suspend() const noexcept { return {}; }

        struct FinalAwaiter final {
            bool await_ready() const noexcept { return false; }
            void await_suspend(std::coroutine_handle<promise_type> handle) const noexcept {
                handle.promise().state->signal();
            }
            void await_resume() const noexcept {}
        };

        FinalAwaiter final_suspend() const noexcept { return {}; }

        void return_value(T result) { value.emplace(std::move(result)); }

        void unhandled_exception() noexcept {
            state->exception = std::current_exception();
        }
    };

    explicit SyncWaitTask(std::coroutine_handle<promise_type> h) noexcept : handle(h) {}
    SyncWaitTask(const SyncWaitTask&) = delete;
    SyncWaitTask& operator=(const SyncWaitTask&) = delete;
    ~SyncWaitTask() {
        if (handle) {
            handle.destroy();
        }
    }

    T run() {
        SyncWaitState state;
        handle.promise().state = &state;
        handle.resume();
        state.wait();
        if (state.exception) {
            std::rethrow_exception(state.exception);
        }
        return std::move(*handle.promise().value);
    }

    std::coroutine_handle<promise_type> handle;
};

template <class T>
T sync_wait(cx::async::Task<T> task) {
    auto runner = [](cx::async::Task<T> inner) -> SyncWaitTask<T> {
        co_return co_await std::move(inner);
    }(std::move(task));
    return runner.run();
}

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool wait_for_pending(const cx::gpui::Dispatcher& dispatcher, std::size_t expected) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (dispatcher.pending() >= expected) {
            return true;
        }
        std::this_thread::yield();
    }
    return dispatcher.pending() >= expected;
}

struct TestModel {
    int value{0};
    std::vector<std::thread::id> execution_threads;
    cx::gpui::Subscription subscription;

    cx::gpui::Element render(cx::gpui::Context<TestModel>&) {
        throw std::logic_error("render not invoked in async view update unit test");
    }
};

void test_async_view_update_runs_on_owner_thread_and_completes_only_when_applied() {
    const auto owner_thread = std::this_thread::get_id();
    cx::gpui::Dispatcher dispatcher(8);
    cx::gpui::View<TestModel> view(TestModel{});

    std::atomic<int> wake_count{0};
    view.on_invalidate([&] { wake_count.fetch_add(1, std::memory_order_relaxed); });

    cx::gpui::AsyncViewUpdater<TestModel> updater(dispatcher, view);
    std::atomic<bool> worker_finished{false};
    cx::gpui::UpdateResult<int> worker_result;

    std::thread worker([&] {
        worker_result = sync_wait(updater.apply_and_notify(
            [](TestModel& model, cx::gpui::Context<TestModel>&) -> int {
                model.value += 21;
                model.execution_threads.push_back(std::this_thread::get_id());
                return model.value * 2;
            }));
        worker_finished.store(true, std::memory_order_release);
    });

    require(wait_for_pending(dispatcher, 1), "expected posted job in dispatcher");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(!worker_finished.load(std::memory_order_acquire),
            "async task must not complete before UI dispatcher applies update");
    require(view.model().value == 0, "view model must not mutate before run_pending");

    const std::size_t ran = dispatcher.run_pending(4);
    require(ran == 1, "expected exactly 1 job executed");

    worker.join();
    require(worker_finished.load(std::memory_order_acquire), "worker must complete after apply");
    require(worker_result.applied(), "result must report Applied");
    require(worker_result.status() == cx::gpui::UpdateStatus::Applied, "status must be Applied");
    require(worker_result.value() == 42, "applied return value mismatch");
    require(view.model().value == 21, "view model value mismatch");
    require(view.model().execution_threads.size() == 1 &&
                view.model().execution_threads[0] == owner_thread,
            "UI update callback must execute on owner thread");
    require(view.needs_frame(), "apply_and_notify must invalidate view");
    require(wake_count.load(std::memory_order_relaxed) == 1, "view wake callback must fire");
}

void test_no_callbacks_after_view_lifetime() {
    cx::gpui::Dispatcher dispatcher(8);
    auto view = std::make_optional<cx::gpui::View<TestModel>>(TestModel{});
    cx::gpui::AsyncViewUpdater<TestModel> updater(dispatcher, *view);

    std::atomic<int> update_calls{0};
    std::atomic<int> applied_calls{0};
    cx::gpui::UpdateResult<void> async_result;

    std::thread worker([&] {
        async_result = sync_wait(updater.apply([&](TestModel&) {
            update_calls.fetch_add(1, std::memory_order_relaxed);
        }));
    });

    require(wait_for_pending(dispatcher, 1), "expected async job queued");

    auto ticket = updater.dispatch(
        [&](TestModel&) { update_calls.fetch_add(1, std::memory_order_relaxed); },
        std::stop_token{},
        [&]() { applied_calls.fetch_add(1, std::memory_order_relaxed); });
    require(dispatcher.pending() == 2, "expected 2 queued jobs before view destruction");

    // Destroy view before dispatcher drains queued updates.
    view.reset();

    const std::size_t ran = dispatcher.run_pending(8);
    require(ran == 2, "dispatcher executes wrapper jobs cleanly");

    worker.join();
    require(update_calls.load(std::memory_order_relaxed) == 0,
            "update callback must never run after view lifetime");
    require(applied_calls.load(std::memory_order_relaxed) == 0,
            "completion callback must never run after view lifetime");
    require(!async_result.applied(), "expired view must not report Applied");
    require(async_result.status() == cx::gpui::UpdateStatus::ViewExpired,
            "async result status must be ViewExpired");
    require(!ticket.applied(), "ticket must not report Applied after view expiration");
    require(ticket.status() == cx::gpui::UpdateStatus::ViewExpired,
            "ticket status must be ViewExpired");
}

void test_bounded_dispatcher_capacity_and_close_semantics() {
    cx::gpui::Dispatcher dispatcher(2);
    cx::gpui::View<TestModel> view(TestModel{});
    cx::gpui::AsyncViewUpdater<TestModel> updater(dispatcher, view);

    auto ticket1 = updater.dispatch([](TestModel& m) { m.value += 1; });
    auto ticket2 = updater.dispatch([](TestModel& m) { m.value += 2; });
    require(dispatcher.pending() == 2, "queue should hold 2 jobs at capacity");

    // 3rd post exceeds bounded capacity.
    std::atomic<int> rejected_calls{0};
    auto rejected_res = sync_wait(updater.apply([&](TestModel&) {
        rejected_calls.fetch_add(1, std::memory_order_relaxed);
    }));
    require(rejected_res.status() == cx::gpui::UpdateStatus::QueueRejected,
            "full queue must reject new update");
    require(!rejected_res.applied(), "rejected update must not report Applied");
    require(rejected_calls.load(std::memory_order_relaxed) == 0,
            "rejected callback must not execute");

    // close() rejects new posts while preserving already accepted jobs.
    dispatcher.close();
    auto closed_res = sync_wait(updater.apply([&](TestModel&) {
        rejected_calls.fetch_add(1, std::memory_order_relaxed);
    }));
    require(closed_res.status() == cx::gpui::UpdateStatus::QueueRejected,
            "closed dispatcher must reject new update");
    require(dispatcher.pending() == 2, "accepted jobs must remain queued after close()");

    require(dispatcher.run_pending(2) == 2, "accepted jobs must drain after close()");
    require(ticket1.applied() && ticket2.applied(), "accepted jobs must apply");
    require(view.model().value == 3, "drained jobs must apply mutations");
    require(rejected_calls.load(std::memory_order_relaxed) == 0,
            "rejected callbacks must never execute");
}

void test_stop_token_and_scope_cancellation() {
    cx::gpui::Dispatcher dispatcher(8);
    cx::gpui::View<TestModel> view(TestModel{});
    cx::gpui::AsyncViewUpdater<TestModel> updater(dispatcher, view);

    // 1) Pre-cancelled stop_token does not even post to Dispatcher.
    std::stop_source pre_stop;
    pre_stop.request_stop();
    std::atomic<int> calls{0};
    auto pre_res = sync_wait(updater.apply(pre_stop.get_token(), [&](TestModel&) {
        calls.fetch_add(1, std::memory_order_relaxed);
    }));
    require(pre_res.status() == cx::gpui::UpdateStatus::Cancelled,
            "pre-stopped token must return Cancelled");
    require(dispatcher.pending() == 0, "pre-stopped token must not post job");

    // 2) In-flight UpdateScope cancellation resumes awaiter immediately without running UI callback.
    cx::gpui::UpdateScope scope;
    cx::gpui::UpdateResult<void> inflight_res;
    std::atomic<bool> worker_done{false};

    std::thread worker([&] {
        inflight_res = sync_wait(updater.apply(scope.token(), [&](TestModel&) {
            calls.fetch_add(1, std::memory_order_relaxed);
        }));
        worker_done.store(true, std::memory_order_release);
    });

    require(wait_for_pending(dispatcher, 1), "expected in-flight job queued");
    require(scope.cancel(), "scope.cancel() should cancel");
    worker.join();

    require(worker_done.load(std::memory_order_acquire),
            "cancelled worker must resume without waiting for UI drain");
    require(inflight_res.status() == cx::gpui::UpdateStatus::Cancelled,
            "in-flight cancelled update must report Cancelled");

    // 3) Ticket cancellation before run_pending.
    std::atomic<int> applied_cb{0};
    auto ticket = updater.dispatch(
        [&](TestModel&) { calls.fetch_add(1, std::memory_order_relaxed); },
        std::stop_token{},
        [&]() { applied_cb.fetch_add(1, std::memory_order_relaxed); });
    require(ticket.cancel(), "ticket.cancel() should succeed while pending");
    require(ticket.status() == cx::gpui::UpdateStatus::Cancelled,
            "ticket status must be Cancelled");

    // Drain dispatcher: neither cancelled job should invoke callbacks.
    (void)dispatcher.run_pending(8);
    require(calls.load(std::memory_order_relaxed) == 0,
            "cancelled jobs must not invoke update callbacks");
    require(applied_cb.load(std::memory_order_relaxed) == 0,
            "cancelled jobs must not invoke completion callbacks");
}

void test_dispatcher_destroyed_before_drain_completes_as_dropped() {
    auto dispatcher = std::make_optional<cx::gpui::Dispatcher>(4);
    cx::gpui::View<TestModel> view(TestModel{});
    cx::gpui::AsyncViewUpdater<TestModel> updater(*dispatcher, view);

    std::atomic<int> calls{0};
    cx::gpui::UpdateResult<int> result;
    std::thread worker([&] {
        result = sync_wait(updater.apply([&](TestModel&) -> int {
            calls.fetch_add(1, std::memory_order_relaxed);
            return 7;
        }));
    });

    require(wait_for_pending(*dispatcher, 1), "expected job queued before dispatcher destruction");

    // Destroy dispatcher without running pending jobs.
    dispatcher.reset();
    worker.join();

    require(calls.load(std::memory_order_relaxed) == 0,
            "dropped job must not invoke callback");
    require(!result.applied(), "dropped job must not report Applied");
    require(result.status() == cx::gpui::UpdateStatus::DispatcherDropped,
            "dropped job must report DispatcherDropped");
}

void test_exception_in_ui_callback_reports_failed_and_preserves_queue() {
    cx::gpui::Dispatcher dispatcher(8);
    cx::gpui::View<TestModel> view(TestModel{});
    cx::gpui::AsyncViewUpdater<TestModel> updater(dispatcher, view);

    std::atomic<int> applied_after_failure{0};
    cx::gpui::UpdateResult<int> failing_result;
    cx::gpui::UpdateResult<int> succeeding_result;

    std::thread worker1([&] {
        failing_result = sync_wait(updater.apply(
            [](TestModel&) -> int { throw std::runtime_error("ui failure"); }));
    });
    require(wait_for_pending(dispatcher, 1), "expected failing job queued");

    std::thread worker2([&] {
        succeeding_result = sync_wait(updater.apply([&](TestModel& m) -> int {
            m.value = 99;
            applied_after_failure.fetch_add(1, std::memory_order_relaxed);
            return m.value;
        }));
    });
    require(wait_for_pending(dispatcher, 2), "expected second job queued");

    require(dispatcher.run_pending(2) == 2, "both jobs should process cleanly");
    worker1.join();
    worker2.join();

    require(failing_result.status() == cx::gpui::UpdateStatus::Failed,
            "throwing callback must produce Failed status");
    require(!failing_result.applied(), "failed callback must not report Applied");
    require(static_cast<bool>(failing_result.error()), "failed result must retain exception_ptr");

    bool rethrew = false;
    try {
        failing_result.rethrow_if_failed();
    } catch (const std::runtime_error& ex) {
        rethrew = (std::string(ex.what()) == "ui failure");
    }
    require(rethrew, "rethrow_if_failed must rethrow original exception");

    require(succeeding_result.applied() && succeeding_result.value() == 99,
            "subsequent queued job must still apply");
    require(applied_after_failure.load(std::memory_order_relaxed) == 1,
            "subsequent callback must execute");
}

void test_owned_state_weak_lifetime_and_view_invalidation_reuse() {
    const auto owner_thread = std::this_thread::get_id();
    cx::gpui::Dispatcher dispatcher(8);
    cx::gpui::View<TestModel> view(TestModel{});

    auto state = std::make_optional<cx::gpui::OwnedState<std::string>>("initial");
    auto invalidation_sub = cx::gpui::bind_view_invalidation(*state, view.context());

    std::vector<std::string> observed;
    std::vector<std::thread::id> observer_threads;
    auto observer_sub = state->subscribe([&](const std::string& next) {
        observed.push_back(next);
        observer_threads.push_back(std::this_thread::get_id());
    });

    cx::gpui::AsyncStateUpdater<std::string> state_updater(dispatcher, *state);
    cx::gpui::UpdateResult<void> set_res;
    cx::gpui::UpdateResult<void> update_res;

    std::thread worker([&] {
        set_res = sync_wait(state_updater.set("step1"));
        update_res = sync_wait(state_updater.update([](std::string& s) { s += "+step2"; }));
    });

    require(wait_for_pending(dispatcher, 1), "expected state set job");
    require(dispatcher.run_pending(1) == 1, "expected set job executed");
    require(wait_for_pending(dispatcher, 1), "expected state update job");
    require(dispatcher.run_pending(1) == 1, "expected update job executed");
    worker.join();

    require(set_res.applied() && update_res.applied(), "state updates must succeed");
    require(state->get() == "step1+step2", "state value mismatch");
    require(observed.size() == 2 && observed[0] == "step1" && observed[1] == "step1+step2",
            "State::subscribe observers must receive each update");
    require(observer_threads.size() == 2 &&
                observer_threads[0] == owner_thread &&
                observer_threads[1] == owner_thread,
            "State observers must execute on owner thread");
    require(view.needs_frame(), "bind_view_invalidation must notify view");

    // Verify weak expiration prevents callbacks after OwnedState is reset.
    std::atomic<int> expired_calls{0};
    auto ticket = state_updater.dispatch(
        [&](cx::gpui::State<std::string>&) {
            expired_calls.fetch_add(1, std::memory_order_relaxed);
        });
    require(dispatcher.pending() == 1, "expected state ticket queued");

    invalidation_sub.reset();
    observer_sub.reset();
    state.reset();
    require(state_updater.expired(), "WeakState must report expired after OwnedState reset");

    require(dispatcher.run_pending(1) == 1, "dispatcher drains expired state job");
    require(expired_calls.load(std::memory_order_relaxed) == 0,
            "expired state callback must not run");
    require(ticket.status() == cx::gpui::UpdateStatus::ViewExpired,
            "expired state ticket must report ViewExpired");
}

void test_wrong_owner_thread_blocks_callback_and_fails() {
    cx::gpui::View<TestModel> view(TestModel{});
    cx::gpui::OwnedState<int> owned_state(10);
    const auto view_context=view.context();
    const auto weak_state=owned_state.weak();

    std::atomic<int> callback_calls{0};
    cx::gpui::UpdateResult<void> view_res;
    cx::gpui::UpdateResult<void> state_res;
    bool dispatcher_threw = false;

    std::thread wrong_ui_thread([&] {
        cx::gpui::Dispatcher wrong_dispatcher(4);
        cx::gpui::AsyncViewUpdater<TestModel> view_updater(wrong_dispatcher, view_context);
        cx::gpui::AsyncStateUpdater<int> state_updater(wrong_dispatcher, weak_state);

        std::thread async_caller([&] {
            view_res = sync_wait(view_updater.apply([&](TestModel&) {
                callback_calls.fetch_add(1, std::memory_order_relaxed);
            }));
            state_res = sync_wait(state_updater.apply([&](cx::gpui::State<int>&) {
                callback_calls.fetch_add(1, std::memory_order_relaxed);
            }));
        });

        require(wait_for_pending(wrong_dispatcher, 1), "expected view job");
        try {
            (void)wrong_dispatcher.run_pending(1);
        } catch (const std::logic_error&) {
            dispatcher_threw = true;
        }

        require(wait_for_pending(wrong_dispatcher, 1), "expected state job");
        (void)wrong_dispatcher.run_pending(1);
        async_caller.join();
    });

    wrong_ui_thread.join();
    require(dispatcher_threw, "Context::post must reject wrong owner thread");
    require(callback_calls.load(std::memory_order_relaxed) == 0,
            "callbacks must never run on non-owner thread");
    require(view_res.status() == cx::gpui::UpdateStatus::Failed,
            "wrong-thread view update must fail");
    require(state_res.status() == cx::gpui::UpdateStatus::Failed,
            "wrong-thread state update must fail");
}

} // namespace

int main() {
    test_async_view_update_runs_on_owner_thread_and_completes_only_when_applied();
    test_no_callbacks_after_view_lifetime();
    test_bounded_dispatcher_capacity_and_close_semantics();
    test_stop_token_and_scope_cancellation();
    test_dispatcher_destroyed_before_drain_completes_as_dropped();
    test_exception_in_ui_callback_reports_failed_and_preserves_queue();
    test_owned_state_weak_lifetime_and_view_invalidation_reuse();
    test_wrong_owner_thread_blocks_callback_and_fails();
    std::cout << "All gpui_async_view_updates tests passed.\n";
    return 0;
}
