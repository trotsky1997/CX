# Optional Async FileRef Executor Composition (`cx/fs/async.hpp`)

## Purpose and Isolation

`support/cx/fs/async.hpp` provides an optional, header-only composition layer that schedules bounded whole-file reads from `cx::fs::FileRef` (`support/cx/fs/ref.hpp`) onto `cx::async::Executor` (`support/cx/async/executor.hpp`).

- **Optional isolated include**: Baseline `cx::core`, `cx::fs`, and `cx::async` headers do not include `support/cx/fs/async.hpp`. Consumers opt in by including `<cx/fs/async.hpp>`.
- **No extra pool or duplicated I/O backend**: Work runs directly on the caller-supplied `cx::async::Executor` and delegates directly to `FileRef::bytes(io::ReadOptions)` and `FileRef::text(io::ReadOptions)`.
- **Module macro guard**: Standard and project includes are guarded by `#ifndef CX_FS_BUILDING_MODULE`, matching `support/cx/fs/ref.hpp`.

## Public API

All functions live in `namespace cx::fs`:

```cpp
[[nodiscard]] inline Result<std::future<Result<Buffer, ContentError>>, cx::async::ExecutorError>
read_bytes(cx::async::Executor& executor, FileRef file, io::ReadOptions options = {});

[[nodiscard]] inline Result<std::future<Result<Buffer, ContentError>>, cx::async::ExecutorError>
read_bytes(cx::async::Executor& executor, Path path, io::ReadOptions options = {});

[[nodiscard]] inline Result<std::future<Result<Text, ContentError>>, cx::async::ExecutorError>
read_text(cx::async::Executor& executor, FileRef file, io::ReadOptions options = {});

[[nodiscard]] inline Result<std::future<Result<Text, ContentError>>, cx::async::ExecutorError>
read_text(cx::async::Executor& executor, Path path, io::ReadOptions options = {});
```

### Return Types and Error Channels

- **Submission result (`cx::async::ExecutorError`)**: Returned directly by `Executor::try_submit` (`closed`, `full`, or `submission_failure`). When submission fails, no filesystem I/O occurs.
- **Execution result (`std::future<Result<Buffer|Text, ContentError>>`)**: Produced by `FileRef::bytes(options)` or `FileRef::text(options)`, preserving `ContentError` (`open_failed`, `read_failed`, `close_failed`) with `FileError`, `io::ReadError<FileError>`, and optional `secondary_close_error`.
- **Path validation**: Unchecked UTF-8 strings should still be validated upfront via `cx::fs::file(std::string_view)` / `cx::file(std::string_view)` (`Result<FileRef, PathError>`) before calling `read_bytes` or `read_text`.
- **Allocation exceptions**: Standard allocation exceptions from `std::make_shared<const FileRef>` prior to `try_submit` propagate to the caller; allocation exceptions thrown inside `FileRef::bytes` or `FileRef::text` on the worker are captured by `std::packaged_task` and rethrown on `future.get()`.

## Ownership and Scheduling Safety

- `read_bytes` and `read_text` take `FileRef` (or `Path`, forwarded into `FileRef(std::move(path))`) and `io::ReadOptions` by value.
- `FileRef` is moved into `std::make_shared<const FileRef>(std::move(file))` and `io::ReadOptions` is copied by value into the submitted closure.
- `std::shared_ptr<const FileRef>` guarantees that:
  - No borrowed references to caller-owned `FileRef`, `Path`, or `options` (and no references to moved-from caller variables) exist across scheduling.
  - `Executor::Job` (`std::function<void(std::stop_token)>`) remains satisfied even if `FileRef` is noncopyable (move-only).
  - `*owner` is invoked as a `const FileRef&` lvalue, matching `FileRef::bytes(io::ReadOptions) const &` and `FileRef::text(io::ReadOptions) const &` (whose rvalue `&&` and `const &&` overloads are `= delete`).

## Limitations

1. **Blocking Worker Execution**:
   `FileRef::bytes` and `FileRef::text` perform synchronous, blocking filesystem I/O (`open_read`, `io::read_bytes` / `io::read_text` with a 16 KiB stack scratch buffer, and `File::close()`). While a read is executing, that `Executor` worker thread is blocked until the operation finishes or reaches `io::ReadOptions` limits.
2. **No Cancel-Before-Start or Mid-Read Cancellation**:
   `Executor::try_submit` supplies a `std::stop_token` to each job, and `Executor::request_stop()` requests stop on `stop_source_`. However:
   - `FileRef::bytes` and `FileRef::text` do not take a `std::stop_token` and cannot be interrupted mid-I/O.
   - `ContentError` has private constructors (`friend class FileRef`) and represents only `open_failed`, `read_failed`, and `close_failed`—there is no cancellation error code. Because the scheduled job returns `Result<Buffer|Text, ContentError>` directly, even if `executor.request_stop()` is called while a job is still queued before starting on a worker, the job still executes `FileRef::bytes` / `FileRef::text` rather than fabricating an error.
   - `Executor::worker_loop()` drains all queued jobs after `closed_` is set (`if (queue_.empty()) return;`), so `Executor::shutdown()` does not discard already-queued reads.

## `Executor` Lifetime Contract

- `read_bytes` and `read_text` use `Executor&` only synchronously during `Executor::try_submit`; the queued closure does not capture `Executor&`.
- Callers must keep the `Executor` alive during the `read_bytes` / `read_text` call.
- Per `Executor` (`support/cx/async/executor.hpp`), `Executor::shutdown()` and `Executor::~Executor()` (which calls `(void)shutdown()`) must only be invoked from a **non-worker thread**. Calling `shutdown()` from a worker returns `ExecutorError::self_join`, and destroying `Executor` from a worker causes `std::jthread` teardown to attempt joining itself.
- `Executor::shutdown()` / `~Executor()` sets `closed_ = true`, waits for all queued jobs (including queued file reads) and all in-flight blocking worker reads to finish, and joins every worker thread.

## Verification Status

Source and documentation are uncompiled and untested; authored strictly against `support/cx/fs/ref.hpp` and `support/cx/async/executor.hpp`.
