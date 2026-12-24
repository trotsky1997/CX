# `cx::async::Task` Implementation Notes

## Overview

[`support/cx/async/task.hpp`](../../support/cx/async/task.hpp) provides a header-only, lazy C++23 coroutine primitive (`cx::async::Task<T>` and `cx::async::Task<void>`). It has no dependency on schedulers, OS I/O, threads, or `cx::Result`, and guards standard library `#include`s (`<coroutine>`, `<exception>`, `<optional>`, `<stdexcept>`, `<type_traits>`, `<utility>`) with `#ifndef CX_ASYNC_BUILDING_MODULE` for named module builds.

## Ownership and Frame Lifecycle

- **Move-only handle ownership:** `Task` owns a `std::coroutine_handle<promise_type>`. Copy construction and copy assignment are deleted; move construction and move assignment transfer the handle and null out the source.
- **Single destruction:** `~TaskBase()` and move-assignment destroy any non-null handle at most once. External callers cannot construct a `Task` from a raw `std::coroutine_handle`.
- **Lazy start:** `PromiseBase::initial_suspend()` returns `std::suspend_always`. Calling a coroutine allocates and initializes the frame without executing its body.
- **Symmetric transfer on completion:** `PromiseBase::final_suspend()` returns `FinalAwaiter`, whose `await_suspend` resumes the stored `continuation_` handle via symmetric transfer (`return continuation;`) or `std::noop_coroutine()` when no continuation is registered.

## `co_await` Rvalue Ownership and Lvalue Lifetime

`Task` defines distinct ref-qualified `operator co_await` overloads and deletes `const` overloads (`const &`, `const &&`):

1. **Rvalue `co_await` (`operator co_await() &&` -> `OwnedAwaiter`):**
   - Transfers ownership of `handle_` (`std::exchange(handle_, nullptr)`) into `OwnedAwaiter`, leaving the temporary or moved `Task` empty.
   - `OwnedAwaiter::~OwnedAwaiter()` destroys the coroutine frame when the `co_await` expression finishes (or if the outer coroutine is destroyed while suspended).
   - `OwnedAwaiter::await_resume()` returns `T` by value (moving from `std::optional<T>` and resetting it) or `void`, preventing dangling references into the destroyed frame.

2. **Lvalue `co_await` (`operator co_await() &` -> `BorrowAwaiter`):**
   - Borrows `handle_` without taking ownership; the lvalue `Task` remains responsible for destroying the frame in `~Task()`.
   - **Caller lifetime requirement:** The owner of the lvalue `Task` must keep it alive, unmoved, and undestroyed until the `co_await` completes.
   - `BorrowAwaiter::await_resume()` returns `T&` (or `void`) without resetting the stored `std::optional<T>`, so `result()` remains inspectable while the lvalue `Task` stays in scope.

## Explicit Control and Exception Policy

- **`start()`:** Validates that the task is non-empty, unstarted, and not `done()`, marks it started, and calls `handle_.resume()`. Calling `start()` or `co_await` more than once on the same `Task` throws `std::logic_error` (preventing double-resume).
- **`done()`:** Returns `true` only when the handle is valid and `handle_.done()` is `true`.
- **`result()`:** Refuses empty or incomplete (`!done()`) tasks by throwing `std::logic_error`. On completion:
  - If the coroutine exited via an unhandled exception, `std::rethrow_exception(exception_)` rethrows it.
  - On `Task<T>`, `result() &` / `result() const &` return `T&` / `const T&`; `result() &&` moves `T` out by value and resets the promise's `std::optional<T>` (`result() const &&` is deleted). Reading an already-consumed or uninitialized promise throws `std::logic_error`.
  - On `Task<void>`, `result()` verifies `return_void()` ran and returns `void`.
- **Allocation policy:** No custom `get_return_object_on_allocation_failure()` is provided; coroutine frame allocation failures propagate via standard `std::bad_alloc`.

## Concurrency and Event-Loop Contract

- **No busy-looping or built-in scheduler:** `task.hpp` intentionally omits `run()` loops, thread primitives, timers, and I/O.
- **Single event-loop thread:** `Task` performs no synchronization. A coroutine frame must be driven and awaited on a single event-loop thread, and a scheduled coroutine frame must never be destroyed concurrently with a pending resumption.
- **Retention until completion:** When an external awaitable schedules a `Task`'s handle on an event loop, the `Task` owner must retain the `Task` until completion (or until the external operation is cancelled and guaranteed not to resume the handle).
