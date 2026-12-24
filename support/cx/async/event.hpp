#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include <coroutine>
#include <cstddef>
#include <expected>
#include <list>
#include <memory>
#include <utility>
#endif

namespace cx::async {

enum class EventMode { manual_reset, auto_reset };
enum class EventError { cancelled, closed };

namespace detail {
struct EventWaiter {
    std::coroutine_handle<> handle{};
    std::expected<void, EventError> result{};
    bool queued = false;
};

struct EventState {
    using Queue = std::list<std::shared_ptr<EventWaiter>>;
    EventMode mode;
    bool signaled;
    bool closed = false;
    Queue waiters;

    EventState(EventMode m, bool initial) noexcept : mode(m), signaled(initial) {}
};

// Detach and settle the entire batch before invoking user coroutines.
// A resumed coroutine may destroy another waiter in the batch.
inline void finish_event_waiters(EventState::Queue batch,
                                 std::expected<void, EventError> result) {
    for (const auto& waiter : batch) {
        waiter->queued = false;
        waiter->result = result;
    }
    for (const auto& waiter : batch) {
        if (auto handle = std::exchange(waiter->handle, {})) {
            handle.resume();
        }
    }
}
} // namespace detail

/**
 * Thread-confined coroutine event. All operations, including destruction of
 * waiting Tasks, must occur on the same consumer thread. Signal, cancellation
 * and close resume selected waiters inline on that thread, as with the async
 * semaphore. An EventLoop may post operations onto that thread.
 *
 * Manual reset retains a signal until reset(). Auto reset retains at most one
 * signal and releases the oldest waiter per signal. close() permanently
 * closes the event and wakes pending waiters with EventError::closed.
 */
class Event final {
public:
    class WaitAwaiter {
    public:
        WaitAwaiter(const WaitAwaiter&) = delete;
        WaitAwaiter& operator=(const WaitAwaiter&) = delete;
        WaitAwaiter(WaitAwaiter&&) noexcept = default;
        WaitAwaiter& operator=(WaitAwaiter&&) = delete;

        ~WaitAwaiter() {
            if (!waiter_) return;
            waiter_->handle = {};
            if (waiter_->queued) {
                waiter_->queued = false;
                state_->waiters.remove(waiter_);
            }
        }

        [[nodiscard]] bool await_ready() const noexcept { return false; }

        [[nodiscard]] bool await_suspend(std::coroutine_handle<> handle) {
            if (state_->closed) {
                result_ = std::unexpected(EventError::closed);
                return false;
            }
            if (state_->signaled) {
                if (state_->mode == EventMode::auto_reset) state_->signaled = false;
                return false;
            }
            auto waiter = std::make_shared<detail::EventWaiter>();
            waiter->handle = handle;
            state_->waiters.push_back(waiter);
            waiter->queued = true;
            waiter_ = std::move(waiter);
            return true;
        }

        [[nodiscard]] std::expected<void, EventError> await_resume() noexcept {
            return waiter_ ? waiter_->result : result_;
        }

    private:
        friend class Event;
        explicit WaitAwaiter(std::shared_ptr<detail::EventState> state) noexcept
            : state_(std::move(state)) {}

        std::shared_ptr<detail::EventState> state_;
        std::shared_ptr<detail::EventWaiter> waiter_;
        std::expected<void, EventError> result_{};
    };

    explicit Event(EventMode mode, bool initially_signaled = false)
        : state_(std::make_shared<detail::EventState>(mode, initially_signaled)) {}

    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    Event(Event&&) = delete;
    Event& operator=(Event&&) = delete;

    ~Event() { close(); }

    [[nodiscard]] WaitAwaiter wait() const noexcept { return WaitAwaiter(state_); }

    void signal() {
        auto state = state_;
        if (state->closed) return;
        if (state->mode == EventMode::manual_reset) {
            state->signaled = true;
            detail::EventState::Queue batch;
            batch.splice(batch.end(), state->waiters);
            detail::finish_event_waiters(std::move(batch), {});
        } else if (state->waiters.empty()) {
            state->signaled = true;
        } else {
            // Keep the selected node alive even if its frame is destroyed.
            auto waiter = state->waiters.front();
            state->waiters.pop_front();
            waiter->queued = false;
            if (auto handle = std::exchange(waiter->handle, {})) {
                handle.resume();
            }
        }
    }

    void reset() noexcept {
        if (!state_->closed) state_->signaled = false;
    }

    // Cancel the current pending waits. Future waits remain usable.
    void cancel_waiters() {
        auto state = state_;
        detail::EventState::Queue batch;
        batch.splice(batch.end(), state->waiters);
        detail::finish_event_waiters(std::move(batch), std::unexpected(EventError::cancelled));
    }

    void close() {
        auto state = state_;
        if (state->closed) return;
        state->closed = true;
        state->signaled = false;
        detail::EventState::Queue batch;
        batch.splice(batch.end(), state->waiters);
        detail::finish_event_waiters(std::move(batch), std::unexpected(EventError::closed));
    }

    [[nodiscard]] bool is_closed() const noexcept { return state_->closed; }
    [[nodiscard]] bool is_signaled() const noexcept { return state_->signaled; }
    [[nodiscard]] std::size_t pending_waiters() const noexcept { return state_->waiters.size(); }

private:
    std::shared_ptr<detail::EventState> state_;
};

} // namespace cx::async
