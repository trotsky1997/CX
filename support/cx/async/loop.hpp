#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include <chrono>
#include <condition_variable>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <stop_token>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
#endif

namespace cx::async {

enum class LoopError : std::uint8_t {
    queue_full,
    timer_limit_reached,
    stopped,
    invalid_callback,
    already_running,
    cancelled,
};

[[nodiscard]] constexpr std::string_view to_string(LoopError err) noexcept {
    switch (err) {
        case LoopError::queue_full: return "queue_full";
        case LoopError::timer_limit_reached: return "timer_limit_reached";
        case LoopError::stopped: return "stopped";
        case LoopError::invalid_callback: return "invalid_callback";
        case LoopError::already_running: return "already_running";
        case LoopError::cancelled: return "cancelled";
    }
    return "unknown";
}

struct TimerTicket {
    std::uint64_t value = 0;

    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return value != 0; }
    friend constexpr bool operator==(TimerTicket, TimerTicket) noexcept = default;
};

struct LoopConfig {
    std::size_t max_ready_jobs = 1024;
    std::size_t max_timers = 1024;
};

struct LoopStats {
    std::size_t pending_ready = 0;
    std::size_t pending_timers = 0;
    bool stopped = false;
    bool running = false;
};

namespace detail {
struct LoopState;

struct SleepControl {
    std::mutex mutex;
    std::coroutine_handle<> handle;
    TimerTicket ticket{};
    bool cancelled = false;
    bool cancellation_requested = false;
    bool armed = false;
    bool dispatch_pending = false;
    std::weak_ptr<LoopState> state;
};

struct TimerSlot {
    std::chrono::steady_clock::time_point deadline{};
    std::uint64_t ticket = 0;
    std::uint64_t sequence = 0;
    std::function<void()> callback;
    std::size_t heap_index = 0;
    bool active = false;
};

struct LoopState {
    LoopConfig config{};
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::function<void()>> ready_queue;
    // Internal cancellation resumptions are separate from user-posted bounded work.
    std::deque<std::function<void()>> cancellation_queue;
    std::vector<TimerSlot> timer_slots;
    std::vector<std::size_t> free_timer_slots;
    std::vector<std::size_t> timer_heap;
    std::unordered_map<std::uint64_t, std::size_t> ticket_to_slot;
    std::uint64_t next_ticket = 1;
    std::uint64_t next_sequence = 1;
    bool stopped = false;
    bool running = false;
    bool prefer_timer_next = false;

    explicit LoopState(LoopConfig cfg) noexcept : config(cfg) {}

    [[nodiscard]] bool is_earlier(std::size_t lhs_slot, std::size_t rhs_slot) const noexcept {
        const auto& a = timer_slots[lhs_slot];
        const auto& b = timer_slots[rhs_slot];
        if (a.deadline != b.deadline) {
            return a.deadline < b.deadline;
        }
        return a.sequence < b.sequence;
    }

    void sift_up(std::size_t heap_idx) noexcept {
        const std::size_t moving = timer_heap[heap_idx];
        while (heap_idx > 0) {
            const std::size_t parent_idx = (heap_idx - 1) / 2;
            const std::size_t parent_slot = timer_heap[parent_idx];
            if (!is_earlier(moving, parent_slot)) {
                break;
            }
            timer_heap[heap_idx] = parent_slot;
            timer_slots[parent_slot].heap_index = heap_idx;
            heap_idx = parent_idx;
        }
        timer_heap[heap_idx] = moving;
        timer_slots[moving].heap_index = heap_idx;
    }

    void sift_down(std::size_t heap_idx) noexcept {
        const std::size_t size = timer_heap.size();
        const std::size_t moving = timer_heap[heap_idx];
        while (true) {
            const std::size_t left = 2 * heap_idx + 1;
            if (left >= size) {
                break;
            }
            std::size_t best = left;
            const std::size_t right = left + 1;
            if (right < size && is_earlier(timer_heap[right], timer_heap[left])) {
                best = right;
            }
            const std::size_t best_slot = timer_heap[best];
            if (!is_earlier(best_slot, moving)) {
                break;
            }
            timer_heap[heap_idx] = best_slot;
            timer_slots[best_slot].heap_index = heap_idx;
            heap_idx = best;
        }
        timer_heap[heap_idx] = moving;
        timer_slots[moving].heap_index = heap_idx;
    }

    [[nodiscard]] std::uint64_t allocate_ticket() noexcept {
        if (next_ticket == 0) {
            next_ticket = 1;
        }
        while (ticket_to_slot.contains(next_ticket)) {
            ++next_ticket;
            if (next_ticket == 0) {
                next_ticket = 1;
            }
        }
        return next_ticket++;
    }

    [[nodiscard]] std::function<void()> pop_timer_at(std::size_t heap_idx) noexcept {
        const std::size_t slot_idx = timer_heap[heap_idx];
        const std::size_t last_slot_idx = timer_heap.back();
        timer_heap.pop_back();
        if (heap_idx < timer_heap.size()) {
            timer_heap[heap_idx] = last_slot_idx;
            timer_slots[last_slot_idx].heap_index = heap_idx;
            if (heap_idx > 0 && is_earlier(last_slot_idx, timer_heap[(heap_idx - 1) / 2])) {
                sift_up(heap_idx);
            } else {
                sift_down(heap_idx);
            }
        }
        auto& slot = timer_slots[slot_idx];
        ticket_to_slot.erase(slot.ticket);
        auto cb = std::exchange(slot.callback, {});
        slot.active = false;
        slot.ticket = 0;
        slot.sequence = 0;
        slot.heap_index = 0;
        free_timer_slots.push_back(slot_idx);
        return cb;
    }
};

struct ConsumerGuard {
    LoopState& state;
    ~ConsumerGuard() {
        std::lock_guard lock(state.mutex);
        state.running = false;
    }
};

template <class Rep, class Period>
[[nodiscard]] inline std::chrono::steady_clock::time_point deadline_after(
    std::chrono::duration<Rep, Period> delay) noexcept {
    using clock = std::chrono::steady_clock;
    if (delay <= delay.zero()) {
        return clock::now();
    }
    const auto now = clock::now();
    using FloatingDuration = std::chrono::duration<long double, clock::duration::period>;
    const long double ticks = FloatingDuration(delay).count();
    const long double room =
        static_cast<long double>((clock::time_point::max() - now).count());
    if (ticks >= room) {
        return clock::time_point::max();
    }
    return now + clock::duration(static_cast<clock::duration::rep>(ticks));
}

[[nodiscard]] inline std::expected<TimerTicket, LoopError> insert_timer_locked(
    LoopState& state,
    std::chrono::steady_clock::time_point deadline,
    std::function<void()> callback) {
    if (!callback) {
        return std::unexpected(LoopError::invalid_callback);
    }
    if (state.stopped) {
        return std::unexpected(LoopError::stopped);
    }
    if (state.timer_heap.size() >= state.config.max_timers) {
        return std::unexpected(LoopError::timer_limit_reached);
    }

    const std::uint64_t ticket_id = state.allocate_ticket();
    std::size_t slot_idx = 0;
    if (!state.free_timer_slots.empty()) {
        slot_idx = state.free_timer_slots.back();
        state.timer_heap.reserve(state.timer_heap.size() + 1);
        state.ticket_to_slot.emplace(ticket_id, slot_idx);
        state.free_timer_slots.pop_back();
    } else {
        const std::size_t new_slot_idx = state.timer_slots.size();
        state.free_timer_slots.reserve(new_slot_idx + 1);
        state.timer_heap.reserve(new_slot_idx + 1);
        state.ticket_to_slot.emplace(ticket_id, new_slot_idx);
        try {
            state.timer_slots.emplace_back();
        } catch (...) {
            state.ticket_to_slot.erase(ticket_id);
            throw;
        }
        slot_idx = new_slot_idx;
    }

    auto& slot = state.timer_slots[slot_idx];
    slot.deadline = deadline;
    slot.ticket = ticket_id;
    slot.sequence = state.next_sequence++;
    slot.callback = std::move(callback);
    slot.active = true;

    const std::size_t heap_idx = state.timer_heap.size();
    state.timer_heap.push_back(slot_idx);
    slot.heap_index = heap_idx;
    state.sift_up(heap_idx);

    if (slot.heap_index == 0) {
        state.cv.notify_one();
    }
    return TimerTicket{ticket_id};
}

[[nodiscard]] inline bool cancel_timer(LoopState& state, TimerTicket ticket) noexcept {
    if (!ticket.valid()) {
        return false;
    }
    std::function<void()> dropped_callback;
    {
        std::lock_guard lock(state.mutex);
        auto it = state.ticket_to_slot.find(ticket.value);
        if (it == state.ticket_to_slot.end()) {
            return false;
        }
        const std::size_t slot_idx = it->second;
        const std::size_t heap_idx = state.timer_slots[slot_idx].heap_index;
        dropped_callback = state.pop_timer_at(heap_idx);
        if (heap_idx == 0) {
            state.cv.notify_one();
        }
    }
    return true;
}

// Both timer and cancellation jobs retain the gate, never a naked handle.
// Frame destruction closes this gate even after a job has left the timer heap.
inline void dispatch_sleep(const std::shared_ptr<SleepControl>& control) {
    std::coroutine_handle<> resume;
    {
        std::lock_guard lock(control->mutex);
        if (control->cancelled || !control->handle) return;
        if (!control->armed) {
            control->dispatch_pending = true;
            return;
        }
        control->ticket = {};
        resume = std::exchange(control->handle, {});
    }
    // Dispatch and frame destruction remain serialized by the single consumer
    // contract; no loop/control lock is held across user coroutine execution.
    resume.resume();
}

inline void request_sleep_cancellation(const std::shared_ptr<SleepControl>& control) {
    TimerTicket ticket;
    {
        std::lock_guard lock(control->mutex);
        if (control->cancelled || !control->handle || control->cancellation_requested) return;
        control->cancellation_requested = true;
        ticket = control->ticket;
    }
    auto state = control->state.lock();
    if (!state) return;
    std::function<void()> dropped;
    {
        std::lock_guard lock(state->mutex);
        auto found = state->ticket_to_slot.find(ticket.value);
        if (found != state->ticket_to_slot.end())
            dropped = state->pop_timer_at(state->timer_slots[found->second].heap_index);
        if (!state->stopped) {
            state->cancellation_queue.emplace_back([control] { dispatch_sleep(control); });
            state->cv.notify_one();
        }
    }
    // Destroy the removed timer callback outside the loop mutex.
}

inline void abandon_sleep(const std::shared_ptr<SleepControl>& control) noexcept {
    TimerTicket ticket;
    {
        std::lock_guard lock(control->mutex);
        control->cancelled = true;
        control->handle = {};
        control->armed = false;
        control->dispatch_pending = false;
        ticket = std::exchange(control->ticket, {});
    }
    if (auto state = control->state.lock()) (void)cancel_timer(*state, ticket);
}

[[nodiscard]] inline std::function<void()> pop_next_locked(
    LoopState& state,
    bool has_ready,
    bool has_due_timer) noexcept {
    const bool pick_timer = has_due_timer && (!has_ready || state.prefer_timer_next);
    if (pick_timer) {
        state.prefer_timer_next = false;
        return state.pop_timer_at(0);
    }
    state.prefer_timer_next = true;
    if (!state.cancellation_queue.empty()) {
        auto cb = std::move(state.cancellation_queue.front());
        state.cancellation_queue.pop_front();
        return cb;
    }
    auto cb = std::move(state.ready_queue.front());
    state.ready_queue.pop_front();
    return cb;
}

[[nodiscard]] inline std::function<void()> acquire_next_task(
    LoopState& state,
    bool block) {
    std::unique_lock lock(state.mutex);
    while (true) {
        if (state.stopped) {
            return {};
        }
        const auto now = std::chrono::steady_clock::now();
        const bool has_ready = !state.ready_queue.empty() || !state.cancellation_queue.empty();
        const bool has_due_timer =
            !state.timer_heap.empty() &&
            state.timer_slots[state.timer_heap.front()].deadline <= now;
        if (has_ready || has_due_timer) {
            return pop_next_locked(state, has_ready, has_due_timer);
        }
        if (!block) {
            return {};
        }
        if (state.timer_heap.empty()) {
            state.cv.wait(lock, [&state] {
                return state.stopped || !state.ready_queue.empty() ||
                       !state.cancellation_queue.empty() || !state.timer_heap.empty();
            });
        } else {
            const auto next_deadline = state.timer_slots[state.timer_heap.front()].deadline;
            // Chunk long waits to avoid OS/steady_clock overflow on time_point::max().
            constexpr auto max_wait_chunk = std::chrono::hours(24);
            const auto remaining = next_deadline - now;
            const auto wait_until_tp =
                remaining > max_wait_chunk ? (now + max_wait_chunk) : next_deadline;
            state.cv.wait_until(lock, wait_until_tp, [&state, next_deadline] {
                return state.stopped || !state.ready_queue.empty() ||
                       !state.cancellation_queue.empty() || state.timer_heap.empty() ||
                       state.timer_slots[state.timer_heap.front()].deadline < next_deadline;
            });
        }
    }
}

} // namespace detail

class EventLoop {
  public:
    using clock = std::chrono::steady_clock;
    using time_point = clock::time_point;
    using duration = clock::duration;
    using callback_type = std::function<void()>;

    /**
     * @brief Awaiter for cooperative timer sleep on EventLoop.
     *
     * Lifetime and cancellation contract:
     * - Holds a weak_ptr to LoopState and a shared SleepControl gate.
     * - If the coroutine frame is destroyed before the timer fires, ~SleepAwaiter()
     *   marks SleepControl::cancelled and cancels the pending TimerTicket.
     * - EventLoop::stop() drops pending timers without resuming suspended coroutines on
     *   foreign threads; the owning Task/handle must destroy suspended frames after stop().
     * - Callers must not destroy an owning Task concurrently with run()/run_one() resuming
     *   that same coroutine handle.
     */
    class SleepAwaiter {
      public:
        SleepAwaiter(std::weak_ptr<detail::LoopState> state, time_point deadline,
                     std::stop_token token = {}) noexcept
            : state_(std::move(state)), deadline_(deadline), token_(token) {}

        SleepAwaiter(const SleepAwaiter&) = delete;
        SleepAwaiter& operator=(const SleepAwaiter&) = delete;

        SleepAwaiter(SleepAwaiter&& other) noexcept
            : state_(std::move(other.state_)),
              deadline_(other.deadline_),
              control_(std::move(other.control_)),
              outcome_(other.outcome_),
              token_(other.token_),
              stop_callback_(std::move(other.stop_callback_)) {}

        SleepAwaiter& operator=(SleepAwaiter&&) = delete;

        ~SleepAwaiter() {
            if (control_) detail::abandon_sleep(control_);
            // Unregistration can wait for a foreign request_stop callback.
            // The gate is already closed and no internal mutex is held here.
            stop_callback_.reset();
        }

        [[nodiscard]] bool await_ready() noexcept {
            if (!token_.stop_requested()) return false;
            outcome_ = std::unexpected(LoopError::cancelled);
            return true;
        }

        bool await_suspend(std::coroutine_handle<> handle) {
            if (token_.stop_requested()) {
                outcome_ = std::unexpected(LoopError::cancelled);
                return false;
            }
            auto state = state_.lock();
            if (!state) {
                outcome_ = std::unexpected(LoopError::stopped);
                return false;
            }
            auto ctrl = std::make_shared<detail::SleepControl>();
            ctrl->handle = handle;
            ctrl->state = state;
            control_ = ctrl;
            std::expected<TimerTicket, LoopError> res;
            {
                std::lock_guard lock(state->mutex);
                res = detail::insert_timer_locked(*state, deadline_, [ctrl] { detail::dispatch_sleep(ctrl); });
                if (res) {
                    std::lock_guard ctrl_lock(ctrl->mutex);
                    ctrl->ticket = *res;
                }
            }
            if (!res) {
                detail::abandon_sleep(ctrl);
                control_.reset();
                outcome_ = std::unexpected(res.error());
                return false;
            }
            // A token can become requested between the early test and here.
            // stop_callback may therefore invoke inline in its constructor.
            try {
                if (token_.stop_possible())
                    stop_callback_ = std::make_unique<StopCallback>(token_, [ctrl] {
                        detail::request_sleep_cancellation(ctrl);
                    });
            } catch (...) {
                detail::abandon_sleep(ctrl);
                control_.reset();
                throw;
            }
            {
                // Allocate any deferred dispatch before publishing armed.
                // All paths taking both locks use loop -> control order.
                std::lock_guard state_lock(state->mutex);
                std::lock_guard ctrl_lock(ctrl->mutex);
                if (ctrl->dispatch_pending && !state->stopped) {
                    state->cancellation_queue.emplace_back([ctrl] { detail::dispatch_sleep(ctrl); });
                    state->cv.notify_one();
                }
                ctrl->dispatch_pending = false;
                ctrl->armed = true;
            }
            // A consumer may now resume/destroy the awaiter. No member access
            // or potentially throwing work follows publication.
            return true;
        }

        std::expected<void, LoopError> await_resume() noexcept {
            auto control = std::move(control_);
            stop_callback_.reset();
            bool cancelled = false;
            if (control) {
                {
                    std::lock_guard lock(control->mutex);
                    cancelled = control->cancellation_requested;
                }
                detail::abandon_sleep(control);
            }
            if (cancelled) return std::unexpected(LoopError::cancelled);
            return outcome_;
        }

      private:
        std::weak_ptr<detail::LoopState> state_;
        time_point deadline_{};
        std::shared_ptr<detail::SleepControl> control_;
        std::expected<void, LoopError> outcome_{};
        std::stop_token token_{};
        using StopCallback = std::stop_callback<std::function<void()>>;
        std::unique_ptr<StopCallback> stop_callback_{};
    };

    explicit EventLoop(LoopConfig config = {})
        : state_(std::make_shared<detail::LoopState>(config)) {}

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;
    EventLoop(EventLoop&&) noexcept = default;

    EventLoop& operator=(EventLoop&& other) noexcept {
        if (this != &other) {
            if (state_) {
                stop();
            }
            state_ = std::move(other.state_);
        }
        return *this;
    }

    ~EventLoop() {
        if (state_) {
            stop();
        }
    }

    /** Enqueue a callback onto the bounded ready queue from any thread. */
    [[nodiscard]] std::expected<void, LoopError> post(callback_type fn) {
        if (!fn) {
            return std::unexpected(LoopError::invalid_callback);
        }
        if (!state_) {
            return std::unexpected(LoopError::stopped);
        }
        std::lock_guard lock(state_->mutex);
        if (state_->stopped) {
            return std::unexpected(LoopError::stopped);
        }
        if (state_->ready_queue.size() >= state_->config.max_ready_jobs) {
            return std::unexpected(LoopError::queue_full);
        }
        state_->ready_queue.push_back(std::move(fn));
        state_->cv.notify_one();
        return {};
    }

    /** Schedule a callback to run on or after `when`, bounded by `max_timers`. */
    [[nodiscard]] std::expected<TimerTicket, LoopError> schedule_at(
        time_point when,
        callback_type fn) {
        if (!fn) {
            return std::unexpected(LoopError::invalid_callback);
        }
        if (!state_) {
            return std::unexpected(LoopError::stopped);
        }
        std::lock_guard lock(state_->mutex);
        return detail::insert_timer_locked(*state_, when, std::move(fn));
    }

    /** Schedule a callback after `delay`, clamping overflow to time_point::max(). */
    template <class Rep, class Period>
    [[nodiscard]] std::expected<TimerTicket, LoopError> schedule_after(
        std::chrono::duration<Rep, Period> delay,
        callback_type fn) {
        return schedule_at(detail::deadline_after(delay), std::move(fn));
    }

    /** Cancel a pending timer before it executes; returns false if already fired/unknown. */
    bool cancel(TimerTicket ticket) noexcept {
        if (!state_) {
            return false;
        }
        return detail::cancel_timer(*state_, ticket);
    }

    /**
     * Block on the single consumer until one ready job or due timer runs, or stop() is called.
     * Returns true if a callback ran, false if stopped.
     */
    std::expected<bool, LoopError> run_one() {
        return run_impl<bool>(/*block=*/true, /*single_step=*/true);
    }

    /**
     * Non-blocking single step: runs one ready job or currently due timer if available.
     * Returns true if a callback ran, false if idle or stopped.
     */
    std::expected<bool, LoopError> poll_one() {
        return run_impl<bool>(/*block=*/false, /*single_step=*/true);
    }

    /**
     * Block on the single consumer, running ready jobs and timers until stop() is called.
     * Returns the count of executed callbacks.
     */
    std::expected<std::size_t, LoopError> run() {
        return run_impl<std::size_t>(/*block=*/true, /*single_step=*/false);
    }

    /**
     * Non-blocking drain: runs ready jobs and due timers until none remain or stop() is called.
     * Returns the count of executed callbacks.
     */
    std::expected<std::size_t, LoopError> run_until_idle() {
        return run_impl<std::size_t>(/*block=*/false, /*single_step=*/false);
    }

    /**
     * Stop the loop, wake any blocked run()/run_one(), and destroy pending ready/timer callbacks
     * outside the internal mutex.
     */
    void stop() noexcept {
        if (!state_) {
            return;
        }
        std::deque<callback_type> dropped_ready;
        std::vector<detail::TimerSlot> dropped_slots;
        {
            std::lock_guard lock(state_->mutex);
            if (state_->stopped) {
                return;
            }
            state_->stopped = true;
            dropped_ready.swap(state_->ready_queue);
            dropped_ready.insert(dropped_ready.end(),
                std::make_move_iterator(state_->cancellation_queue.begin()),
                std::make_move_iterator(state_->cancellation_queue.end()));
            state_->cancellation_queue.clear();
            dropped_slots.swap(state_->timer_slots);
            state_->timer_heap.clear();
            state_->ticket_to_slot.clear();
            state_->free_timer_slots.clear();
            state_->cv.notify_all();
        }
    }

    /** Re-enable a stopped loop when no consumer is active. */
    [[nodiscard]] std::expected<void, LoopError> reset() noexcept {
        if (!state_) {
            return std::unexpected(LoopError::stopped);
        }
        std::lock_guard lock(state_->mutex);
        if (state_->running) {
            return std::unexpected(LoopError::already_running);
        }
        state_->stopped = false;
        state_->prefer_timer_next = false;
        return {};
    }

    [[nodiscard]] SleepAwaiter sleep_until(time_point when) const noexcept {
        return SleepAwaiter(state_, when);
    }

    [[nodiscard]] SleepAwaiter sleep_until(time_point when, std::stop_token token) const noexcept {
        return SleepAwaiter(state_, when, token);
    }

    template <class Rep, class Period>
    [[nodiscard]] SleepAwaiter sleep_for(
        std::chrono::duration<Rep, Period> delay) const noexcept {
        return SleepAwaiter(state_, detail::deadline_after(delay));
    }

    template <class Rep, class Period>
    [[nodiscard]] SleepAwaiter sleep_for(
        std::chrono::duration<Rep, Period> delay, std::stop_token token) const noexcept {
        return SleepAwaiter(state_, detail::deadline_after(delay), token);
    }

    [[nodiscard]] LoopConfig config() const noexcept {
        return state_ ? state_->config : LoopConfig{};
    }

    [[nodiscard]] bool stopped() const noexcept {
        if (!state_) {
            return true;
        }
        std::lock_guard lock(state_->mutex);
        return state_->stopped;
    }

    [[nodiscard]] bool running() const noexcept {
        if (!state_) {
            return false;
        }
        std::lock_guard lock(state_->mutex);
        return state_->running;
    }

    [[nodiscard]] LoopStats stats() const noexcept {
        if (!state_) {
            return LoopStats{.stopped = true};
        }
        std::lock_guard lock(state_->mutex);
        return LoopStats{
            .pending_ready = state_->ready_queue.size(),
            .pending_timers = state_->timer_heap.size(),
            .stopped = state_->stopped,
            .running = state_->running,
        };
    }

  private:
    template <class ResultT>
    std::expected<ResultT, LoopError> run_impl(bool block, bool single_step) {
        auto state = state_;
        if (!state) {
            return std::unexpected(LoopError::stopped);
        }
        {
            std::lock_guard check_lock(state->mutex);
            if (state->running) {
                return std::unexpected(LoopError::already_running);
            }
            if (state->stopped) {
                if constexpr (std::is_same_v<ResultT, bool>) {
                    return false;
                } else {
                    return std::size_t{0};
                }
            }
            state->running = true;
        }
        detail::ConsumerGuard guard{*state};
        std::size_t executed = 0;

        while (true) {
            callback_type task = detail::acquire_next_task(*state, block);
            if (!task) {
                break;
            }
            task();
            ++executed;
            if (single_step) {
                break;
            }
        }

        if constexpr (std::is_same_v<ResultT, bool>) {
            return executed > 0;
        } else {
            return executed;
        }
    }

    std::shared_ptr<detail::LoopState> state_;
};

} // namespace cx::async
