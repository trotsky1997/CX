# `AsyncChannel<T>` (Coroutine-Only Bounded Channel)

Header: `support/cx/async/async_channel.hpp`  
Namespace: `cx::async`

`AsyncChannel<T>` is a single-threaded, coroutine-only bounded FIFO channel for transferring owned `T` values between C++23 coroutines using `co_await`. It is completely separate from the blocking `Channel` and uses no locks, condition variables, atomics, thread pools, or global state.

## Thread Safety and Execution Model

- **Not thread-safe.** All operations (`send`, `receive`, `try_send`, `try_receive`, `close`, inspection, and destruction of the channel or awaiting `Task`s) must occur on the same thread.
- **Same-thread inline continuations.** When a `send` or `try_send` satisfies a waiting receiver, or a `receive` / `try_receive` frees buffer space for a waiting sender (or completes a rendezvous when `capacity == 0`), or `close()` wakes waiting operations, the peer `std::coroutine_handle<>` is resumed inline on the caller's thread after state updates are complete.

## Element Requirements

`T` must satisfy `cx::async::AsyncChannelElement<T>`:

- Object type (`std::is_object_v<T>`), non-`const`, non-`volatile`.
- `std::is_nothrow_move_constructible_v<T>`.
- `std::is_nothrow_destructible_v<T>`.

Move-only types (such as `std::unique_ptr`) are supported. `try_send(const T&)` is additionally constrained on `std::copy_constructible<T>` and performs any copy before mutating channel state.

## Capacity and Independent Waiter Bounds

`AsyncChannelOptions` configures:

- `capacity`: Maximum buffered items (`0` selects unbuffered rendezvous mode; default `1`). Buffer slots are pre-allocated once at construction.
- `max_send_waiters`: Maximum number of concurrently suspended `send` awaiters (default `1024`), bounded independently of `capacity`.
- `max_receive_waiters`: Maximum number of concurrently suspended `receive` awaiters (default `1024`), bounded independently of `capacity`.

If `co_await ch.send(...)` or `co_await ch.receive()` cannot complete immediately and the corresponding waiter queue is already at its limit, the awaiter does not suspend and completes immediately with `ChannelErrorCode::WaiterLimitExceeded`.

## Operations and Typed Errors

| Operation | Return Type | Behavior |
| --- | --- | --- |
| `co_await ch.send(value)` | `std::expected<void, ChannelError>` | Delivers directly to FIFO waiting receiver, else buffers if space remains, else suspends in FIFO sender queue. Returns `Closed` or `WaiterLimitExceeded` on failure. |
| `co_await ch.receive()` | `std::expected<T, ChannelError>` | Pops oldest buffered item (and admits oldest waiting sender if open), else takes from FIFO waiting sender (rendezvous), else returns `Closed` if closed or suspends in FIFO receiver queue. |
| `ch.try_send(value)` | `std::expected<void, ChannelError>` | Non-suspending send; returns `Closed` or `Full` without queuing. |
| `ch.try_receive()` | `std::expected<T, ChannelError>` | Non-suspending receive; returns `Closed` (when closed and drained) or `Empty` (when open and empty). |
| `ch.close()` | `void` | Idempotently closes the channel and resumes all waiting senders and receivers inline with `Closed`. |

`ChannelError` exposes `code` (`ChannelErrorCode::Closed`, `Empty`, `Full`, `WaiterLimitExceeded`), `code_string()`, and `message()`.

## Close and Drain Semantics

- Calling `close()` sets the channel closed and wakes all currently waiting senders and receivers inline with `ChannelErrorCode::Closed`.
- Items already present in the buffer prior to `close()` remain available via `co_await receive()` and `try_receive()` until the buffer is drained (`is_drained() == true`), after which receives return `ChannelErrorCode::Closed`.
- All `send()` and `try_send()` calls after `close()` fail immediately with `ChannelErrorCode::Closed`.

## Lifetime and Cancellation

- **No `std::stop_token` support.** Cancellation is performed either by destroying the owning coroutine `Task` or by calling `ch.close()`.
- **Awaiter deregistration.** Destroying a suspended `Task` destroys its `SendAwaiter` / `ReceiveAwaiter`, whose destructor unlinks the intrusive waiter node from the channel state.
- **Shared state lifetime.** Internal channel state is managed by `std::shared_ptr<State>` held by `AsyncChannel<T>`, active awaiters, and stack guards during inline resumptions. Shared state safely outlives the `AsyncChannel<T>` object while suspended waits or active guards exist.
- **Channel destruction.** Destroying `AsyncChannel<T>` releases the handle's `std::shared_ptr<State>` reference without resuming waiting coroutines from the destructor; call `close()` explicitly when waiting coroutines should wake with `Closed`.

## Module Build Guard

When including `support/cx/async/async_channel.hpp` inside a C++23 module unit that uses `import std;`, define `CX_ASYNC_BUILDING_MODULE` before `#include` to suppress standard library `#include` directives.
