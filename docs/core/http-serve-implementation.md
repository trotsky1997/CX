# HTTP Bounded `serve_many` Implementation

## Overview

`support/cx/http/serve.hpp` provides a header-only, bounded multi-request loop (`cx::http::serve_many`) built directly on top of `cx::http::serve_one` and caller-owned `cx::net::Listener` and `cx::http::Handler` instances.

Design boundaries:
- Caller retains full ownership of `net::Listener` (binding, listening, closing) and `Handler`.
- No background threads, no global signal handlers, and no server lifecycle/daemon startup.
- All includes are guarded by `#ifndef CX_HTTP_BUILDING_MODULE` to match `support/cx/http/exchange.hpp`.

## Public API (`namespace cx::http`)

### Options & Policies
- `FailurePolicy::stop_on_first` (default): stops immediately after the first failed `serve_one` call, setting `stop_reason = ServeStopReason::failure_policy_stopped`.
- `FailurePolicy::continue_on_failure`: continues after failed `serve_one` calls until `result.failed >= options.max_failures` (`ServeStopReason::max_failures_reached`) or another bound/stop condition is reached.
- `ServeManyOptions`:
  - `server`: `ServerOptions` forwarded to each `serve_one` call.
  - `max_requests` (default `64`): hard upper bound on `serve_one` attempts. If `0`, `serve_many` returns immediately with `ServeStopReason::max_requests_reached`.
  - `max_failures` (default `1`): upper bound on failed `serve_one` calls under `FailurePolicy::continue_on_failure` (checked after a failure occurs, so `0` also stops on the first failure without blocking zero-failure runs).
  - `failure_policy` (default `FailurePolicy::stop_on_first`).
  - `cancellation`: `cx::async::Cancellation` (`StopToken` + `Deadline`).
  - `stop_token`: optional `std::stop_token`.
  - `should_stop`: optional `std::function<bool()>` predicate.

### Results & Error Aggregation
- `ServeFailure`: records `attempt_index`, `accepted` (`error.code != ExchangeErrorCode::accept`), and the exact `ExchangeError` (`code`, `operation`, `native_error`).
- `ServeResult`:
  - `attempted`: total `serve_one` calls executed (`attempted == completed + failed`).
  - `accepted`: calls where a connection was accepted (every completed call, plus failed calls whose error code is not `ExchangeErrorCode::accept`).
  - `completed`: calls where `serve_one` succeeded.
  - `failed`: calls where `serve_one` returned an `ExchangeError` (`failed == failures.size()`).
  - `stop_reason`: `ServeStopReason` indicating why the loop ended.
  - `async_stop_reason`: `std::optional<cx::async::StopReason>` populated when stopped by `options.cancellation.token`.
  - `failures`: ordered `std::vector<ServeFailure>` preserving every exact `ExchangeError`.
  - Helpers: `ok()`, `has_failures()`, `last_error()`, plus `to_string(FailurePolicy)` and `to_string(ServeStopReason)`.

## Cancellation & Blocking Limitations

- `options.cancellation.token`, `options.stop_token`, `options.cancellation.deadline`, and `options.should_stop` are checked **only between requests** (before each `serve_one` call).
- Because `serve_one` executes synchronous blocking socket operations on `net::Listener`, `serve_many` **cannot** abort an in-progress blocked `accept()` or `read()` call and does **not** provide true asynchronous cancellation.
- Source status: authored as C++23 header/documentation only; uncompiled and untested in this deliverable.
