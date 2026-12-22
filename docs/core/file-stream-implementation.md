# CX Core Synchronous File Stream Endpoints (`cx::fs::File`)

The independent `cxcore-fs@0.1.0` native package exports module `cx.fs`, re-exports its `cxcore@0.7.0` dependency, and implements native-path, move-only synchronous file stream endpoints in `support/cx/fs/file.hpp` (`namespace cx::fs`), reusing `cx::Path`, `cx::Result`, `cx::Bytes`/`cx::MutableBytes`, and the existing `cx::io` Reader/Writer protocols (`stream.hpp`, `transfer.hpp`, `read.hpp`).

`support/cx/core.hpp` is intentionally **not** modified so basic Core consumers do not parse or link file-stream headers.

## Backend Scope

- Implemented as an initial C-runtime stdio byte-stream backend (`std::fread`/`std::fwrite` with element size `1`, `std::ferror`, `std::feof`, `std::fflush`, `std::fclose`).
- This is **not** a custom libc replacement, syscall/ABI proof, async I/O runtime, or raw OS handle wrapper.
- **Native path handling**:
  - Windows opens via `::_wfopen(path.native().c_str(), ...)` using binary modes `L"rb"`, `L"wb"`, `L"ab"`, and `L"wbx"` (UCRT exclusive `_O_EXCL`), preserving native UTF-16/long paths without narrow-string roundtrips, `ccs=` Unicode modes, or global locale/stdio changes.
  - POSIX opens via `std::fopen(path.native().c_str(), ...)` using binary modes `"rb"`, `"wb"`, `"ab"`, and `"wbx"`, preserving raw native path bytes without C++ `codecvt` locale translation.
  - Empty `cx::Path` values are rejected with `FileErrorCode::open_failed` before invoking the C runtime open function (avoiding Windows UCRT's invalid parameter handler).
- **Exceptions**: Underlying C stdio calls do not throw C++ I/O exceptions. Wrapper operations are not blanket-marked `noexcept` so any standard allocation exceptions in surrounding callers/wrappers propagate normally.
- **Private FFI boundary**: All raw `std::FILE *` types (`OwnedFile`, `FileCloser`, `StdioReadOutcome`, `StdioWriteOutcome`) and the six narrow `[[cx::unsafe("ffi")]]` primitives (`open_stdio_read`, `open_stdio_write`, `stdio_read_bytes`, `stdio_write_bytes`, `stdio_flush`, `stdio_close`) live inside `class File`'s `private:` section (accessible only to `File` and friend factories `open_read` / `open_write`), not in any externally nameable namespace. `File` exposes no `get()`, `release()`, or raw handle access, and all public `File` methods remain outside unsafe blocks. The attribute is guarded by `__has_cpp_attribute(cx::unsafe)` for standard compilers.

## Public API (`namespace cx::fs`)

- `enum class WriteMode : std::uint8_t`:
  - `truncate` (`"wb"` / `L"wb"`) — creates a new file or **immediately truncates an existing destination to 0 bytes upon open** (even if closed without writing).
  - `append` (`"ab"` / `L"ab"`) — creates a new file or opens an existing destination for appending.
  - `create_new` (`"wbx"` / `L"wbx"`) — single atomic exclusive creation; fails without modifying any existing target (never uses a race-prone `exists()`-then-open precheck).
  - Any other underlying `std::uint8_t` value (e.g., `static_cast<WriteMode>(255)`) is rejected before I/O with `FileErrorCode::invalid_write_mode` (`"cx.fs.invalid_write_mode"`) — never silently falling through to truncate — and the private backend defensively refuses unknown modes as well.
- `class FileError` (`FileErrorCode` + `FileOperation`):
  - Fixed-message typed error record with stable `cx.fs.*` codes (`open_failed`, `invalid_write_mode`, `closed`, `wrong_mode`, `read_failed`, `write_failed`, `flush_failed`, `close_failed`, `invalid_backend_count`).
  - Preserves foundational 2-byte `cx::Error` unchanged and never stores or echoes paths or file contents.
  - Factory open failures (`open_failed`) are distinct from opening an existing 0-byte file (which succeeds and yields `io::Read{0, true}`). Detailed OS `errno` classifications are not fabricated where not reliably recovered.
- `open_read(const Path &) -> Result<File, FileError>`
- `open_write(const Path &, WriteMode) -> Result<File, FileError>`
- `class File` (move-only `std::unique_ptr<std::FILE, FileCloser>`; no raw handle access; copy deleted; move transfers ownership and leaves source closed/inactive; destructor cleanup is best-effort fallback):
  - `is_open() const noexcept -> bool`
  - `read_some(MutableBytes) & -> Result<io::Read, FileError>`
  - `write_some(Bytes) & -> Result<std::size_t, FileError>`
  - `flush() & -> Result<void, FileError>`
  - `close() & -> Result<void, FileError>`

## Exact Byte, Progress, and Durability Semantics

- **Direct byte spans**: `MutableBytes::data()` (`std::byte *`) and `Bytes::data()` (`const std::byte *`) pass directly as `void *` / `const void *` to `std::fread` / `std::fwrite` with element size `1` (no `reinterpret_cast` and no hidden second staging buffer). Returned counts are validated against the requested byte count before use.
- **Zero-progress-on-error protocol**:
  - A returned error from `read_some` or `write_some` always guarantees zero newly delivered/accepted bytes in that call.
  - If `std::fread` returns `got > 0` with `std::ferror(fp) != 0`, `read_some` returns `io::Read{got, false}` first and latches `read_failed` to report zero new progress on the next nonempty call (never losing a prefix, never calling `clearerr`, never retrying).
  - Read EOF is reported **only** from `std::feof(fp) != 0`; `got == 0` with neither `feof` nor `ferror` returns `io::Read{0, false}` so generic helpers surface `no_progress` without fabricating EOF.
  - If `std::fwrite` returns `wrote > 0` with `std::ferror(fp) != 0` or `wrote < requested`, `write_some` returns `wrote` first and latches `write_failed` for the next nonempty `write_some`, `flush`, or `close`. `wrote == 0` on a nonempty request latches and fails immediately with zero new progress.
- **Empty requests**: Closed or wrong-mode handles always fail with `closed`/`wrong_mode` and zero I/O. On an open valid-mode handle, `read_some({})` returns `io::Read{0, false}` without probing EOF, and `write_some({})` returns `0` without flushing.
- **Close semantics**: `close()` marks the `File` closed/inactive and detaches the owned `std::FILE *` **before** calling `std::fclose`, reporting `close_failed` on failure (or a latched write error) and ensuring a failed close is never retried by a second `close()` or destructor cleanup.
- **Durability boundary**: Buffered `fwrite` acceptance is **not** disk durability, and `flush()` (`std::fflush`) is userspace buffer flushing, **not** `fsync` / `FlushFileBuffers`.
- **Out of scope for this slice**: raw handle access, async I/O, seek, directory snapshots, file identity/same-file-copy detection, atomic replacement, high-level path copy, and filesystem containment guarantees.

## Verification & Remaining Boundaries

- Verified on Windows (`windows-x64-gnu`) with private CXC in ordinary C++23 and Strict C++23 (`-fcx-safety=strict -Wall -Wextra -Werror`) using ordinary `-I support` (`tests/core_file.cpp`, `CORE_FILE_STDIO_OK`), plus a compile-only negative verifying that external access to `cx::fs::File::stdio_close` fails C++ private access checks (`build/file-stream-review/evidence.json`, keeping prior `build/file-stream/` and `build/file-stream-stdio/` evidence untouched).
- Deterministic native partial write/flush failure (e.g., `/dev/full`) and directory-read failure (`EISDIR`) are not fabricated on Windows and are covered separately from this module/package increment by the coordinator's header tests.

## Official package consumption

`cx-index/sources/cxcore-fs` contains the license, manifest, module interface and
an exact copy of the canonical FS header. The module imports Core and defines
the file API in an exported `extern "C++"` block; its std headers live in the
global module fragment. The internal module-build macro only skips textual
Core/std includes. It does not change class access control or FFI safety scopes.

`cxcore-model@0.3.0` is a separate four-file release selecting the same Core
0.7.0. Its implementation is byte-identical to Model bridge 0.2.0. Neither
bridge version nor the file package adds dependencies to base Core; old Core
and Model material is unchanged.

The pure-module [`examples/core-files`](../../examples/core-files) validates an
explicit descriptor with owning Text/Path fields and performs real synchronous
I/O only on its fixed project `.cx` file. Linux combined frontend `6a8b1f6e`
and Windows frontend `85ab06a2` each pass offline add/lock, six cold translation
units, and run. All six units use the six C++29 profile flags; the five authored
units use Strict, while SDK `cx.json` keeps its existing SDK safety mode.
`tests/core_files_package.py` records source materials, exact commands, tool
pins, the single resolved Core 0.7.0, and final file bytes. It also checks that
a module consumer cannot call the private stdio-close primitive; no rejected
program is executed. This focused package validation does not repeat the
backend fault matrix or claim a syscall/runtime implementation proof.
