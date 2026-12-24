# CX Core Open File Identity (`cx::fs::FileIdentity` and `File::identity()`)

This increment adds native identity querying for an already-open `cx::fs::File` handle without leaking platform headers into `support/cx/fs/file.hpp` or exposing raw `FILE *` / OS handles.

## Public API (`support/cx/fs/file.hpp`)

- `enum class FileIdentityDomain : std::uint8_t { posix_dev_ino, windows_file_id_128 };`
- `class FileIdentity` (fixed-size, trivially copyable, no default constructor, no dynamic allocation, value getters only):
  - `domain() const noexcept -> FileIdentityDomain`
  - `volume() const noexcept -> std::uint64_t`
  - `file_id() const noexcept -> std::array<std::byte, 16>`
  - `operator==` compares `domain`, `volume`, and all 16 `file_id` bytes.
- `FileErrorCode` additions:
  - `identity_failed` (`"cx.fs.identity_failed"`)
  - `identity_unsupported` (`"cx.fs.identity_unsupported"`)
- `FileOperation` addition:
  - `identity` (`"File::identity"`)
- `File::identity() const & -> Result<FileIdentity, FileError>` (rvalue overloads deleted; closed/moved-from handles fail with `FileErrorCode::closed` without any native call).

## Out-of-Line Platform Backend

- Implemented in `support/cx/fs/file_identity.ipp` and compiled via the two-TU wrapper `support/cx/fs/file_identity.cpp` (so `<windows.h>`, `<io.h>`, `<sys/stat.h>`, `<unistd.h>`, and Win32 macros never leak into consumers of `support/cx/fs/file.hpp`, and `CX_FS_BUILDING_MODULE` is preserved for future `cx.fs` module packaging).
- **Windows**: `::_fileno` + `::_get_osfhandle` + `::GetFileInformationByHandleEx(h, FileIdInfo, &info, sizeof(info))` (requiring `_WIN32_WINNT >= 0x0602` inside `file_identity.ipp`). Retains full 64-bit `VolumeSerialNumber` plus all 16 bytes of `FILE_ID_128`. Never falls back to truncated 64-bit file IDs or fabricated zeros; unsupported filesystems/handles (`ERROR_INVALID_FUNCTION`, `ERROR_NOT_SUPPORTED`, `ERROR_INVALID_PARAMETER`) report `FileErrorCode::identity_unsupported`.
- **POSIX**: `::fileno` + `::fstat`. Validates return codes before reading `struct stat`, validates `std::in_range<std::uint64_t>(st_dev)` and `sizeof(st_ino) <= 16` (non-negative if signed) rather than silently truncating, and encodes the full `st_ino` into the 16-byte `file_id` array.
- Narrow audited `[[cx::unsafe("ffi")]]` scopes wrap only the native C/OS calls; `File::identity()` never mutates stream mode, cursor, buffered data, pending error state, access permissions, or handle ownership.

## Semantic Boundaries

- `FileIdentity` identifies **simultaneously open resources** (e.g., to detect same-file aliasing before copy/overwrite operations).
- It is **not** a content hash, timestamp, durable path lookup token, cross-reboot identifier, or filesystem snapshot.
- On Windows, C runtime `_wfopen` opens files without `FILE_SHARE_DELETE`, so renaming a file while a `cx::fs::File` handle is live may be rejected by the OS sharing layer (unlike POSIX `rename(2)`). This is an OS sharing property of the C stdio open mode, not an identity failure; live-handle identity remains intact and post-close rename preserves the file's `FILE_ID_128`.
- Higher-level same-file copy, directory snapshots, and atomic replacement remain deferred. Open-resource identity is available in the separate `cxcore-fs@0.2.0` package and module `cx.fs`.

## Verification

- Verified on Windows (`windows-x64-gnu`) with private CXC in ordinary C++23 and Strict C++23 (`-fcx-safety=strict -Wall -Wextra -Werror`) compiling and linking `tests/core_file_identity.cpp` + `support/cx/fs/file_identity.cpp` with ordinary `-I support` (`build/file-identity/evidence.json`).
- The coordinator separately verified the Linux native two-TU backend. The package/module consumption below uses the accepted Linux signedness correction.
- The original Windows sandbox denied hardlink creation. The coordinator ran the exact existing ordinary and Strict executables under the parent host token; both verified a real hardlink. Windows live rename was rejected while the stdio handle remained open, followed by successful close/rename/reopen with preserved identity. Linux verified live rename and preservation of the read cursor/buffer.

## Native package and out-of-line module consumption

`cxcore-fs@0.2.0` lives in `cx-index/sources/cxcore-fs-0-2-0` as six source
material files: license, manifest, module interface, public header, identity
implementation `.ipp`, and ordinary backend TU. It depends exactly on Core
0.7.0; Model bridge 0.3.0 shares that version in the example. The old FS 0.1.0
and all Core/Model materials remain unchanged.

The interface's global module fragment includes `array` and its other standard
header dependencies. It re-exports Core and exports the file API through
`extern "C++"`, preserving ordinary header entity attachment. The separate
backend is an ordinary TU that imports `cx.fs` and then includes the `.ipp`.
Platform headers stay in that TU. The `.ipp` directly includes `<expected>`
for its use of `std::unexpected`; importing Core's Result alias does not make
that standard name visible. The first real module build exposed and retained
this missing direct dependency, which had been hidden by textual includes.

[`examples/core-file-identity`](../../examples/core-file-identity) imports only
`cx.fs` and `cx.core.model`, with no textual Core/Model/FS headers or `std`
module. Its test fixture creates an actual hard link in a new owned project
after build. The program compares simultaneous original/alias handles and an
independent file, writes Unicode and embedded NUL content, queries identity
without consuming the alias cursor, and reads through `read_text`/`transfer`.
It also checks the closed-handle error and the existing Model schema/errors.

Linux combined frontend `6a8b1f6e` and Windows frontend `85ab06a2` each pass
offline add/lock, seven cold translation units and run. Every TU uses the six
C++29 profile flags; six authored TUs use Strict, while SDK `cx.json` keeps its
existing SDK safety mode. Each platform retains one compile-only private-FFI
access rejection from an importing TU. The focused CMake test registers the
ordinary two-TU identity test; this package work does not repeat a full Core,
backend-fault, compiler or bootstrap matrix.
