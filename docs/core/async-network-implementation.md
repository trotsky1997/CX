# Async Network Executor Composition

## Overview

`support/cx/net/async.hpp` provides optional header-only composition between `cx::async::Executor` (`support/cx/async/executor.hpp`) and synchronous networking operations (`cx::net::resolve` in `support/cx/net/resolve.hpp` and `cx::net::connect` in `support/cx/net/tcp.hpp`). It is kept separate from `cx/net.hpp` so callers only pull in `<future>` and executor dependencies when opting into executor-backed submission.

## Public API (`namespace cx::net`)

- `submit_resolve(cx::async::Executor& executor, host, std::uint16_t port, ResolveOptions options = {})`
  - Accepts `cx::TextView`, any type convertible to `std::string_view` (`std::string`, `std::string_view`, `const char*`), or any type exposing `.utf8()` convertible to `std::string_view` (such as `cx::Text`).
  - Returns `cx::Result<std::future<cx::Result<ResolveReport, ResolveError>>, cx::async::ExecutorError>` directly from `Executor::try_submit`.
- `submit_connect(cx::async::Executor& executor, Endpoint endpoint)`
  - Returns `cx::Result<std::future<cx::Result<TcpStream, NetError>>, cx::async::ExecutorError>` directly from `Executor::try_submit`.

## Ownership and Lifetime Guarantees

- **Caller-owned executor**: Both functions take `cx::async::Executor&` and delegate exclusively to `executor.try_submit(...)`. No detached threads, secondary thread pools, or global loops are created. Per `Executor`'s lifetime contract, the caller must ensure the executor is destroyed or `shutdown()` is invoked from a non-worker thread.
- **No borrowed temporaries**:
  - `submit_resolve` copies (or moves from an rvalue `std::string`) the hostname bytes into a `std::shared_ptr<std::string>` before submission, captures `port` and `ResolveOptions` by value, and constructs `cx::TextView` inside the worker job via `cx::TextView::check(*owned_host)`.
  - `submit_connect` captures `Endpoint` by value.
- **Copyable job callables**: Capturing the owned hostname via `std::shared_ptr<std::string>` keeps the submitted callable copyable without duplicating string buffers if wrapped in copyable function objects.

## Error Handling and Cancellation Limitations

- **Submission and domain errors preserved**: Queue/executor failures (`ExecutorError::closed`, `ExecutorError::full`, `ExecutorError::submission_failure`, etc.) are returned synchronously in the outer `Result`. DNS and TCP errors (`ResolveError`, including `ResolveErrorCode::invalid_host` if `TextView::check` rejects the hostname inside the job, and `NetError`) are returned inside the `std::future`'s `Result`. Standard allocation failures before `try_submit` propagate as exceptions.
- **Blocking execution and cancellation**: `cx::net::resolve` and `cx::net::connect` are synchronous blocking calls (e.g., `getaddrinfo` and blocking socket `connect`) that do not accept a `std::stop_token`, and `ResolveErrorCode` (`invalid_host`, `system_error`) / `NetError` do not expose a cancellation error variant. Accordingly, these helpers accept the executor's `std::stop_token` as required by `Executor::try_submit` without synthesizing cancellation errors before start, preempting blocked OS calls, or providing nonblocking I/O.
- **Re-entrant waiting**: Blocking on the returned `std::future` from a worker thread belonging to the same `Executor` can deadlock if workers are saturated.

## Verification Status

This header and documentation are uncompiled and untested.
