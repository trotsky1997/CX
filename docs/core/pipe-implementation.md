# Native Anonymous Pipe (`cx::app`)

## Overview

The anonymous pipe primitive provides an optional OS-backed byte-stream pair (`cx::app::Pipe`) for `cx::app` callers, integrating directly with `cx::io::read_exact` and `cx::io::write_all` from `support/cx/core/stream.hpp`.

Files:
- Public interface: `support/cx/app/pipe.hpp`
- Native implementation: `support/cx/app/pipe_native.cpp`

The public header uses no OS headers and guards standard library `#include`s behind `#ifndef CX_APP_BUILDING_MODULE`.

## Ownership and Endpoint State

- `PipeReader` and `PipeWriter` are move-only pImpl wrappers owning their native OS handles (`HANDLE` on Windows, file descriptor on POSIX).
- Copying is deleted on `PipeReader`, `PipeWriter`, and `Pipe`; no raw handles or borrowed temporary endpoints are exposed.
- `Pipe` owns both `reader` and `writer` value members and supports `Pipe::close()` to close both endpoints (always attempting both closes and returning the first error if any).
- `PipeEndpointState` models `open`, `closed`, and `moved_from`:
  - Calling `close()` on an already `closed` or `moved_from` endpoint is an idempotent no-op returning success.
  - Calling `close()` on an `open` endpoint transitions the endpoint to `closed` before releasing the native handle so a handle is never double-closed even if the OS close call reports an error.
  - Calling `read_some` or `write_some` on a `closed` or `moved_from` endpoint fails immediately with `PipeErrorKind::closed` or `PipeErrorKind::moved_from`.
  - Destroying an open endpoint closes its handle automatically.
- `make_pipe(PipeOptions options = {})` allocates the pImpl state via `std::make_unique`; standard allocation exceptions (`std::bad_alloc`) propagate cleanly while RAII handle guards close both OS handles on any failure.

## Error Model

`PipeError` is a non-allocating value type carrying:
- `kind()`: `PipeErrorKind` (`create_failed`, `read_failed`, `write_failed`, `close_failed`, `broken_pipe`, `would_block`, `closed`, `moved_from`)
- `operation_id()`: `PipeOperation` (`none`, `create`, `read_some`, `write_some`, `close`)
- `native_code()`: `std::optional<std::int64_t>` holding `errno` (POSIX) or `GetLastError()` (Windows) for OS-originated failures, or `std::nullopt` for endpoint state errors.
- `domain()` (`"cx.app.pipe"`), `code()`, and `operation()`.

## Platform Behavior

### Windows
- Pipe creation uses `CreatePipe` with `SECURITY_ATTRIBUTES.bInheritHandle = FALSE` by default.
- Callers can explicitly opt specific child ends into inheritance via `PipeOptions{.inherit = PipeInheritance::read_end | write_end | both}`, which applies `SetHandleInformation(..., HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)` only to the requested end(s).
- `ReadFile` failing with `ERROR_BROKEN_PIPE` is reported as EOF (`io::Read{0, true}`).
- `WriteFile` returns partial byte counts directly (including when a partial write precedes an error) and maps zero-progress `ERROR_BROKEN_PIPE` / `ERROR_NO_DATA` to `PipeErrorKind::broken_pipe`.
- `CloseHandle` is guaranteed on all creation failure, explicit close, move-assignment, and destruction paths.

### POSIX
- Pipe creation uses `pipe2(fds, O_CLOEXEC)` where available (with `ENOSYS` fallback to `pipe` + `fcntl(..., F_SETFD, FD_CLOEXEC)`), retrying `EINTR`.
- If `PipeOptions::inherit` opts specific ends into child inheritance, `FD_CLOEXEC` is cleared only for the requested end(s).
- `read_some` retries `read()` on `EINTR`, maps `0` bytes read to EOF (`io::Read{0, true}`), preserves partial reads, and maps `EAGAIN`/`EWOULDBLOCK` to `PipeErrorKind::would_block`.
- `write_some` retries `write()` on `EINTR`, preserves partial write counts, maps `EPIPE` to `PipeErrorKind::broken_pipe`, and maps `EAGAIN`/`EWOULDBLOCK` to `PipeErrorKind::would_block`.
- `close()` invokes `::close()` once without retrying `EINTR`, clearing ownership unconditionally to avoid descriptor-reuse races.

### POSIX `SIGPIPE` Policy
This implementation never modifies process-global signal handlers (`signal` / `sigaction`) or thread signal masks (`pthread_sigmask`). Because POSIX `write(2)` on an anonymous pipe has no portable per-call suppression flag (unlike `MSG_NOSIGNAL` on sockets), writing to a pipe whose read end has closed can deliver `SIGPIPE` to the calling thread unless the host application installs a process or thread `SIGPIPE` policy (for example, ignoring or blocking `SIGPIPE`). When `SIGPIPE` is ignored or blocked, `write_some` returns `PipeErrorKind::broken_pipe` with native code `EPIPE`.

## Scope and Status

- Local anonymous pipes only: no process spawning, no named/remote pipes, no detached threads, and no global environment access.
- Source is delivered uncompiled and untested.
