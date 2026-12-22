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
- Higher-level same-file copy, directory snapshots, atomic replacement, and sealing a new `cxcore-fs` package/module remain deferred to the coordinator.

## Verification

- Verified on Windows (`windows-x64-gnu`) with private CXC in ordinary C++23 and Strict C++23 (`-fcx-safety=strict -Wall -Wextra -Werror`) compiling and linking `tests/core_file_identity.cpp` + `support/cx/fs/file_identity.cpp` with ordinary `-I support` (`build/file-identity/evidence.json`).
- Linux `fstat` and `cx.fs` module integration remain for the coordinator.
