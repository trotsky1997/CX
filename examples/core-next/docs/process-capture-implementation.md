# Process capture implementation

`<cx/app/capture.hpp>` advances the `cx::app` synchronous process API by reusing
`ProcessCommand` and `ProcessStatus` from `<cx/app/process.hpp>` and adding
bounded stdout/stderr capture:

```cpp
struct CaptureOptions {
    std::size_t max_stdout_bytes = std::size_t{1024} * 1024;
    std::size_t max_stderr_bytes = std::size_t{1024} * 1024;
};

struct CapturedProcess {
    ProcessStatus status;
    Buffer stdout_bytes;
    Buffer stderr_bytes;
    bool stdout_truncated = false;
    bool stderr_truncated = false;
};

enum class CaptureStage : std::uint8_t { validate, pipe, spawn, capture, wait, reap };

class CaptureError {
  public:
    CaptureError(CaptureStage stage, std::error_code error = {}) noexcept;
    [[nodiscard]] CaptureStage stage() const noexcept;
    [[nodiscard]] const std::error_code &native_error() const noexcept;
    bool operator==(const CaptureError &) const noexcept = default;
};

[[nodiscard]] Result<CapturedProcess, CaptureError>
run_capture(const ProcessCommand &command, CaptureOptions options = {});
```

## Semantics

- **Command execution**: `ProcessCommand` supplies explicit UTF-8 `executable`,
  additional `argv` elements, and optional `cwd`. No shell is invoked; environment
  variables and standard input are inherited. Empty executables and embedded NUL
  bytes are rejected at `CaptureStage::validate`.
- **Bounded binary capture**: `stdout_bytes` and `stderr_bytes` are owning binary
  `cx::Buffer` values with independent default 1 MiB (`1048576` byte) caps. Both
  pipes are drained concurrently so large output on either stream does not deadlock
  the child. Once a stream reaches its configured cap, its `*_truncated` flag is
  set to `true` and remaining bytes continue to be drained and discarded without
  unbounded buffering.
- **Launch failures vs. captured exit**: Validation, pipe setup, spawn, capture I/O,
  wait, and reap failures return `CaptureError` with a `CaptureStage` and
  `std::error_code` (never retaining paths, arguments, or captured output bytes).
  Nonzero exit codes and POSIX signals return normally in `CapturedProcess::status`.

## Native backends and child-exit drain policy

- **POSIX**: Uses `pipe`, `fcntl` (`FD_CLOEXEC`, `O_NONBLOCK`, and moving pipe
  descriptors above `STDERR_FILENO`), `posix_spawn_file_actions_t` (`adddup2`,
  `addclose`, and Linux `posix_spawn_file_actions_addchdir_np`; other POSIX
  targets report `ENOTSUP` when `cwd` is requested), `posix_spawnp`, `poll`, and
  `waitpid`.
- **Windows**: Uses `CreatePipe`, `SetHandleInformation` (`HANDLE_FLAG_INHERIT`
  cleared on read ends), `STARTUPINFOW` (`STARTF_USESTDHANDLES`), `CreateProcessW`
  with Windows command-line quoting, `PeekNamedPipe`/`ReadFile`,
  `WaitForSingleObject`, and `GetExitCodeProcess`.
- **Child-exit drain policy**: While the direct child is running, both pipes are
  drained concurrently. Once the direct child exits (`waitpid` with `WNOHANG` on
  POSIX or `WAIT_OBJECT_0` on Windows), the parent performs a bounded non-blocking
  drain pass (capped at 16 MiB post-exit) to collect bytes already buffered in the
  pipes and then closes the read ends and returns. A descendant process that
  inherited a pipe write handle therefore cannot hang the caller indefinitely.
  Process-tree termination, timeouts, and asynchronous capture are outside this
  slice.

## Module and build integration

- Public header exposure with `CX_APP_BUILDING_MODULE` defined requires
  `<cx/app/process.hpp>`, `<cx/core/buffer.hpp>`, `<cx/core/result.hpp>`,
  `<cstddef>`, `<cstdint>`, `<string_view>`, `<system_error>`, and `<utility>`.
- The native backend source is `support/cx/app/capture_native.cpp`, which
  includes `support/cx/app/capture_native.ipp`.
- A named module backend must define `CX_APP_CAPTURE_NATIVE_HEADERS_INCLUDED`
  after providing `<algorithm>`, `<array>`, `<cerrno>`, `<cstddef>`, `<cstdint>`,
  `<cstring>`, `<span>`, `<string>`, `<system_error>`, `<utility>`, `<vector>`, and the
  selected platform headers (`<windows.h>` with `WIN32_LEAN_AND_MEAN` and
  `NOMINMAX`, or POSIX `<fcntl.h>`, `<poll.h>`, `<spawn.h>`, `<sys/wait.h>`,
  `<unistd.h>`, and `extern char **environ;`) in its global module fragment,
  include `capture.hpp` with `CX_APP_BUILDING_MODULE` defined, and include
  `capture_native.ipp`. Native platform headers remain confined to
  `capture_native.ipp`.
