# CX Core File Position and Seek (`cx::fs::File`)

This increment adds 64-bit cursor queries and moves to the existing move-only `cx::fs::File`. The public declarations and stable error mappings live in `support/cx/fs/file.hpp`; native operations are defined out of line in `support/cx/fs/file_position.ipp` and included by `support/cx/fs/file_position.cpp`.

## Public API

- `enum class SeekOrigin : std::uint8_t { begin, current, end }` selects an absolute file start, the current cursor, or the file end as the seek base.
- `File::position() const & -> Result<std::uint64_t, FileError>` returns the current non-negative byte-stream position without moving the cursor. Both rvalue overloads are deleted.
- `File::seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::begin) & -> Result<std::uint64_t, FileError>` moves the cursor and returns its resulting position. Both rvalue overloads are deleted.
- Existing `FileErrorCode` and `FileOperation` values retain their numeric order. New codes are appended for `position_failed`, `seek_failed`, `offset_out_of_range`, and `invalid_seek_origin`; new operation identifiers are appended for `position` and `seek`. The `FileError` API continues to expose stable `cx.fs.*` codes and operation names without changing `cx::Error`.

## Behavior and Boundaries

- Both operations accept an open read or write stream. A closed or moved-from stream returns `closed` before any native call.
- If the `File` already has a latched error, either cursor operation returns that error under its own `File::position` or `File::seek` operation identifier. Neither operation clears the latch or calls `clearerr`.
- `seek` rejects an unknown `SeekOrigin` before native I/O. It checks that the signed 64-bit offset is representable by the platform's native offset type before calling the native seek function.
- Windows uses `_ftelli64` and `_fseeki64`. POSIX uses `ftello` and `fseeko`. Negative positions and native query failures return `position_failed`; positions that cannot fit the public unsigned 64-bit result, and requested offsets that cannot fit the native offset type, return `offset_out_of_range`. A native seek failure returns `seek_failed`.
- A successful native seek clears `File`'s remembered EOF state. Failed seeks do not clear it. The operation does not clear any latched stream error. Standard stdio seek behavior may flush buffered output; `seek` does not promise durability or issue an explicit `fsync`/`FlushFileBuffers` call.
- `position` and `seek` preserve ordinary sequential cursor semantics. This API does not add `read_at`, parallel-read guarantees, synchronization, or independent cursors. For a stream opened in append mode, subsequent writes retain the C runtime's append behavior.
- Raw `FILE *` and OS handles remain private. Native calls are wrapped in narrow private audited FFI scopes, and platform declarations remain out of the public header.

## Verification Status

**Untested.** This source addition has not been compiled or executed, and no test, validation, or benchmark command was run for it. No prior evidence is claimed as current verification.
