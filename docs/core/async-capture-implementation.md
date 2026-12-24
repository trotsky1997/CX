# Async Process Capture Composition (`cx::app` + `cx::async`)

## Overview

`support/cx/app/async_capture.hpp` provides an optional, header-only composition layer that schedules `cx::app::run_capture` onto `cx::async::Executor::try_submit` while preserving the typed `Result<CapturedProcess, CaptureError>` outcome inside `std::future`.

This implementation is uncompiled source delivered without build or runtime execution.

## Dependency Isolation and Standalone Target Guidance

- **Guarded away from base headers**: Base `app.hpp` and `async.hpp` must not include `cx/app/async_capture.hpp`, and `async_capture.hpp` does not include `app.hpp` or `async.hpp`. This keeps `cx::app` free of any mandatory dependency on `cx::async` and vice versa.
- **Module guard**: All `#include` directives in `support/cx/app/async_capture.hpp` are wrapped in `#ifndef CX_APP_BUILDING_MODULE`, matching `support/cx/app/capture.hpp`.
- **Standalone header target integration**: Expose `support/cx/app/async_capture.hpp` as an opt-in header-only / interface target (or include it only in targets that explicitly link both the `cx::app` and `cx::async` libraries) so non-async process callers and non-process executor callers pay zero extra dependencies.
- **No duplicate concurrency or process runtime**: No detached `std::thread`, separate thread pool, or duplicate process-spawning backend is introduced. All scheduling goes through `cx::async::Executor::try_submit`, and all child execution goes through `cx::app::run_capture`.

## Public API (`namespace cx::app`)

- `CaptureFuture`: `std::future<Result<CapturedProcess, CaptureError>>`.
- `CaptureSubmitResult`: `Result<CaptureFuture, cx::async::ExecutorError>`.
- `is_capture_cancelled(const CaptureError &)`: returns `true` when `stage() == CaptureStage::validate` and `native_error() == std::make_error_code(std::errc::operation_canceled)`.
- `make_capture_job(ProcessCommand, CaptureOptions = {})` and token overloads: builds the move-constructible callable (`Result<CapturedProcess, CaptureError>(std::stop_token)`) owning command, options, and optional cancel token by value.
- `try_submit_capture(cx::async::Executor &, ProcessCommand, CaptureOptions = {})` and token overloads: submits `make_capture_job(...)` via `executor.try_submit(...)` and returns `CaptureSubmitResult`.

## Ownership and Lifetime

- **No borrowed temporaries**: `ProcessCommand`, `CaptureOptions`, and any caller-supplied `CancelToken` are accepted by value and moved into the callable's captures. Callers may safely pass temporary commands or options.
- **Executor lifetime**: `cx::async::Executor` owns worker `std::jthread` instances and joins them in `shutdown()` / `~Executor()`. Callers must keep the `Executor` alive across submission and must never destroy or call `shutdown()` on the `Executor` from inside a worker thread (which returns `ExecutorError::self_join` from `shutdown()`).
- **Future shared state**: `Executor::try_submit` wraps the callable in a `std::shared_ptr<std::packaged_task<...>>`. Dropping the returned `CaptureFuture` leaves the shared state valid until the job finishes; any exception thrown during `run_capture` (for example an allocation failure) is captured by `std::packaged_task` and rethrown by `CaptureFuture::get()`.

## Cancellation Behavior and Limitations

- **Pre-start cancellation**: Before calling `run_capture`, the job checks `executor_stop.stop_requested()` (triggered via `Executor::request_stop()`) and, when supplied, the caller's token via `detail::is_cancel_requested(...)`. `detail::CancelToken` accepts `std::stop_token` and external public `CancelToken` types exposing `stop_requested()`, `is_cancelled()`, `is_canceled()`, `cancelled()`, or `canceled()`. When cancelled before `run_capture` begins, no process is spawned and the future resolves to `std::unexpected(CaptureError(CaptureStage::validate, std::make_error_code(std::errc::operation_canceled)))`.
- **No mid-process termination**: `cx::app::run_capture(const ProcessCommand &, CaptureOptions)` is synchronous and accepts no stop token or process-termination hook. Once `run_capture` starts on a worker thread, neither `Executor::request_stop()` nor an external `CancelToken` can interrupt or terminate an already-blocking child process.
- **Shutdown draining**: `Executor::shutdown()` sets `closed_ = true` and joins workers after draining queued items without calling `request_stop()`. Callers wishing to skip queued capture jobs during teardown should invoke `Executor::request_stop()` (or cancel their token) before or alongside `shutdown()`.
