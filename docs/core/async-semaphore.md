# AsyncSemaphore and AsyncMutex

Header-only, bounded, single-consumer-thread C++23 coroutine synchronization primitives in `namespace cx::async`.

- Semaphore header: [`support/cx/async/semaphore.hpp`](../../support/cx/async/semaphore.hpp)
- Mutex & scoped guard header: [`support/cx/async/mutex.hpp`](../../support/cx/async/mutex.hpp)

## Threading and Resumption Contract

- **Single-consumer-thread only**: `AsyncSemaphore`, `AsyncMutex`, their awaiters, and their guards are not cross-thread safe and contain no atomic/mutex synchronization or detached threads.
- **Inline resumption (no EventLoop / no post queue)**: `release()`, `unlock()`, `close()`, and guard destruction resume eligible suspended coroutines synchronously inline on the caller's thread. Because wakes do not go through an external bounded post queue, wakes cannot be dropped due to queue overflow.
- **Re-entrancy and owner lifetime**:
  - Awaiters and guards hold `std::shared_ptr<detail::SemaphoreState>`, keeping the shared state alive even if the owning `AsyncSemaphore` or `AsyncMutex` object is moved or destroyed.
  - `release()` and `close()` capture a local `std::shared_ptr` to the shared state and never access `this` after resuming a continuation, so a resumed continuation may safely destroy the owning `AsyncSemaphore`/`AsyncMutex`.
  - Waiters are popped from the queue and their stored `std::coroutine_handle<>` is exchanged to null *before* `handle.resume()` is invoked, guaranteeing at-most-once and exactly-once grant/resume.

## Fairness, Bounded Waiting, and Cancellation

- **Strict FIFO ordering**: New `acquire()` / `try_acquire()` calls do not barge past queued waiters even if `available() >= permits` while another waiter requesting more permits is waiting at the head of the queue.
- **Bounded wait queue**: If `pending_waiters() >= max_waiters`, `acquire()` / `acquire_guard()` / `scoped_lock()` fail immediately without suspending and return `AsyncErrorCode::WaitQueueFull`.
- **Coroutine frame destruction**: Each suspended waiter owns a `std::shared_ptr<detail::WaitNode>` linked into a `std::list`. If the suspended coroutine frame is destroyed before being granted or closed, `~AcquireAwaiter()` marks the node `Cancelled`, clears its handle, erases it from the wait list in $O(1)$ time, and drains subsequent waiters in case the cancelled head waiter was blocking smaller requests behind it. Destroyed handles are never resumed.

## Error Handling (`Result<T>`)

All fallible operations return `cx::async::Result<T>` (`std::expected<T, AsyncError>`). `AsyncError` carries both `AsyncErrorCode code` and `std::string message`, with `code_string()` returning stable snake_case identifiers:

| `AsyncErrorCode` | `code_string()` | Meaning |
| --- | --- | --- |
| `InvalidCapacity` | `invalid_capacity` | `max_count == 0` in `AsyncSemaphore::create` |
| `InvalidPermits` | `invalid_permits` | `permits == 0`, `permits > max_count`, or releasing/disarming an empty guard |
| `CountOverflow` | `count_overflow` | `initial_count > max_count` or `release(n)` exceeds `max_count - available` |
| `WaitQueueFull` | `wait_queue_full` | Waiter count reached `max_waiters` |
| `Closed` | `closed` | Primitive is closed or uninitialized/moved-from |
| `NotLocked` | `not_locked` | `AsyncMutex::unlock()` or `AsyncMutexGuard::unlock()` when not locked |
| `InvalidHandle` | `invalid_handle` | Null `std::coroutine_handle<>` passed to `await_suspend` |

## Public Interfaces

### `AsyncSemaphore` & `AsyncSemaphoreGuard`

- `AsyncSemaphore::create(initial_count, max_count, max_waiters = kDefaultMaxWaiters)` and `AsyncSemaphore::create(SemaphoreConfig)` -> `Result<AsyncSemaphore>`
- `acquire(permits = 1)` -> awaitable yielding `Result<void>`
- `acquire_guard(permits = 1)` -> awaitable yielding `Result<AsyncSemaphoreGuard>`
- `try_acquire(permits = 1)` -> `Result<bool>` (`false` when insufficient permits or waiters queued)
- `try_acquire_guard(permits = 1)` -> `Result<std::optional<AsyncSemaphoreGuard>>`
- `release(permits = 1)` -> `Result<void>`
- `close()` -> sets closed state and resumes all pending waiters inline with `AsyncErrorCode::Closed`
- Inspection: `available()`, `max_count()`, `max_waiters()`, `pending_waiters()`, `is_closed()`, `operator bool()`
- `AsyncSemaphoreGuard` is move-only; its destructor and move-assignment operator release owned permits on unwind.

### `AsyncMutex` & `AsyncMutexGuard`

- `AsyncMutex(max_waiters = kDefaultMaxWaiters)` and `AsyncMutex::create(max_waiters = kDefaultMaxWaiters)` -> `Result<AsyncMutex>`
- `lock()` -> awaitable yielding `Result<void>`
- `scoped_lock()` / `lock_guard()` -> awaitable yielding `Result<AsyncMutexGuard>`
- `try_lock()` -> `Result<bool>`
- `try_scoped_lock()` / `try_lock_guard()` -> `Result<std::optional<AsyncMutexGuard>>`
- `unlock()` -> `Result<void>`
- `close()` -> closes mutex and resumes pending waiters with `AsyncErrorCode::Closed`
- `AsyncMutexGuard` is move-only and unlocks on unwind via `~AsyncSemaphoreGuard()`.

## C++23 Module Guard

Standard library header includes (and `mutex.hpp`'s include of `semaphore.hpp`) are guarded by `#ifndef CX_ASYNC_BUILDING_MODULE`. When compiling a C++23 module unit that provides standard headers in its global module fragment or `import std;`, define `CX_ASYNC_BUILDING_MODULE` before including these headers (and include/import `semaphore.hpp` prior to `mutex.hpp`).
