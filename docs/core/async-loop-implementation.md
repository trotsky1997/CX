# `cx::async::EventLoop` Implementation Notes

## Overview
`support/cx/async/loop.hpp` provides a header-only, C++23 cooperative callback and timer loop (`cx::async::EventLoop`) backed by a mutex and `std::condition_variable` with no spinning and no premature OS-specific I/O multiplexing backend.

## Ownership, Concurrency, and Single-Consumer Execution
- **Shared state**: `EventLoop` owns `std::shared_ptr<detail::LoopState>`. Consumer methods (`run`, `run_one`, `run_until_idle`, `poll_one`) hold a local `std::shared_ptr` while active so destroying or moving an `EventLoop` does not invalidate state mid-call.
- **Thread safety**: `post()`, `schedule_at()`, `schedule_after()`, `cancel()`, `stop()`, `reset()`, and observers (`stopped()`, `running()`, `stats()`) are safe to call from any thread, including from inside running callbacks.
- **Single consumer outside lock**: Only one consumer turn may execute at a time; concurrent or re-entrant `run`/`run_one`/`run_until_idle`/`poll_one` calls fail with `LoopError::already_running`. Callbacks are moved out of `LoopState` before `state->mutex` is released and always execute outside the lock.

## Bounded Capacity and Error Model
- `LoopConfig` caps `max_ready_jobs` (default `1024`) and `max_timers` (default `1024`).
- Overflow returns `std::unexpected(LoopError::queue_full)` from `post()` and `std::unexpected(LoopError::timer_limit_reached)` from `schedule_at()` / `schedule_after()`. `LoopError` is distinct from cancellation/stop types (`StopReason`).
- Pending timers are stored in an indexed binary min-heap (`timer_slots` + `free_timer_slots` + `timer_heap` + `ticket_to_slot`), so `cancel()` frees the timer slot immediately in $O(\log N)$ without leaving tombstones or inflating memory under repeated schedule/cancel churn.
- Ready callbacks and due timers (`deadline <= now`) alternate via `prefer_timer_next` when both are available, preventing starvation in either direction. Equal-deadline timers fire in FIFO order via a monotonic `sequence` tie-breaker.
- Waiting on far-future deadlines (including `steady_clock::time_point::max()`) is chunked into 24-hour `cv.wait_until` slices to prevent clock/OS wait-time overflow.

## `stop()` and Pending Cleanup Contract
- `stop()` sets `stopped = true`, swaps the pending `ready_queue` and `timer_slots` into local containers, clears the heap/index structures, wakes any blocked `run()`/`run_one()` via `cv.notify_all()`, and destroys all pending callbacks outside `state->mutex`.
- `run()` blocks when idle or waiting for future timers until `stop()` is called; use `run_one()` for single-step blocking, `poll_one()` for single-step non-blocking, or `run_until_idle()` to drain ready jobs and currently due timers without blocking.
- `reset()` clears `stopped` only when no consumer is active (`!running`).

## Coroutine `sleep_until` / `sleep_for` Contract
- `sleep_until(time_point)` and `sleep_for(duration)` return `EventLoop::SleepAwaiter`, which yields `std::expected<void, LoopError>` (`stopped` or `timer_limit_reached` on failure) without assuming any specific `Task` promise type.
- `SleepAwaiter` holds `std::weak_ptr<detail::LoopState>` and an owning shared `SleepControl` gate. The gate records the actual timer ticket, handle, abandonment/cancellation flags and registration arming state.
- If the coroutine frame is destroyed before the timer fires, `~SleepAwaiter()` sets `SleepControl::cancelled = true`, clears `SleepControl::handle`, and calls `cancel_timer()` to deregister the pending resume.
- `stop()` clears pending timers without resuming suspended coroutines on foreign threads; owners of suspended coroutine `Task`s must destroy them after `stop()` and must not destroy a `Task` concurrently with the consumer thread resuming its handle.
- `sleep_until(..., std::stop_token)` and `sleep_for(..., std::stop_token)` return `LoopError::cancelled` for a requested token. Already requested tokens complete without creating a timer. Registration owns a nonmovable `std::stop_callback` through a movable unique_ptr and occurs outside loop/control locks, including its possible inline invocation.
- Cancellation removes the recorded timer and queues a shared-gate dispatch on the separate internal cancellation queue, independent of user ready capacity. Timer and cancellation dispatches claim the handle only when actually executed, so a queued or already extracted job cannot resume a frame destroyed before dispatch. A gate suppresses dispatch until registration is complete; normal completion unregisters the callback without holding internal locks.
- `tests/core_sleep_cancel.cpp` contains source coverage for early cancellation, foreign request/consumer resumption, queue and extracted-job abandonment, timer/cancellation single delivery, moving a registered awaiter, ordinary timer completion and a registration/request race. This change only writes source; it has not been compiled or executed.

## Module Guards
Standard library includes in `support/cx/async/loop.hpp` are guarded by `#ifndef CX_ASYNC_BUILDING_MODULE`, matching `support/cx/async/cancellation.hpp`.
