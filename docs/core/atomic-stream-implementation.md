# CX Core bounded streaming atomic replacement

`support/cx/fs/atomic_stream.hpp` adds `cx::fs::write_atomic_from` for
bounded synchronous streaming atomic replacement in trusted destination
directories. It composes existing `TemporaryFile`, `File`, `cx::io::transfer`,
and `cx::fs::detail::atomic_replace_native` declared in `atomic.hpp`.

## API

```cpp
template <class Reader>
Result<AtomicStreamReport, AtomicStreamError<ReaderError>>
write_atomic_from(const Path &target, Reader &reader, MutableBytes scratch,
                  io::TransferOptions options = {});
```

- `target` must pass `detail::valid_atomic_target_form` (non-empty path,
  non-empty filename, not lexical `.` or `..`).
- `options` respects `cx::io::TransferOptions` (`limit` and `exact` are
  mutually exclusive). When a bound of `0` is requested (`limit == 0` or
  `exact == 0`), an empty `scratch` buffer is accepted and replaces `target`
  with a 0-byte file without reading from `reader`. Otherwise `scratch` must be
  non-empty.
- Target form, conflicting `limit`/`exact` options, and missing `scratch` are
  rejected before creating any staging file or reading from `reader`.

## Operation

1. **Same-directory exclusive staging**: The staging parent is `target.parent()`,
   or `"."` when `target` is a relative bare filename with an empty parent
   component. `TemporaryFile::create(staging_parent, "cx-atomic")` creates an
   exclusively owned temporary file in that directory via
   `WriteMode::create_new`. Existing `target` contents are never truncated or
   modified during staging.
2. **Bounded streaming**: `cx::io::transfer(reader, staging.file(), scratch, options)`
   streams directly from the borrowed `reader` into the staging `File` through
   `scratch`, with no whole-body capture buffer and no hidden allocation.
   `reader` is borrowed only until `write_atomic_from` returns and is never
   closed.
3. **Explicit flush and close**: After transfer completes, `staging.file().flush()`
   and `staging.file().close()` run explicitly before replacement so stdio
   buffers are flushed and the handle is released before rename.
4. **Same-directory native replacement**: `detail::atomic_replace_native`
   performs the same-directory native rename/replace (`rename` on POSIX,
   `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING` and without
   `MOVEFILE_COPY_ALLOWED` on Windows) with no copy or truncate fallback. Only
   after replacement succeeds is `TemporaryFile::release()` called to disarm
   staging cleanup.
5. **Owned staging cleanup on failure**: If transfer, flush, close, or commit
   fails, `write_atomic_from` does not retry or automatically resume. It closes
   the staging `File` if still open (without retrying a failed `close()`) and
   calls `TemporaryFile::close_and_remove()` to delete only the owned staging
   path.

## Progress, causes, and boundaries

- `AtomicStreamReport` returns `consumed`, `accepted`, `completion` (`eof`,
  `limit`, or `exact`), and `committed` (`true`).
- `AtomicStreamError<ReaderError>` is path-free and preserves `reason`,
  `consumed`, `accepted`, `pending`, `progressKnown`, `committed` (`false`),
  plus independent optional fields `transferFailure`, `temporaryCause`,
  `readerCause`, `writerCause`, `flushCause`, `closeCause`, `commitCause`, and
  `cleanupCause`.
- If a transfer fails after reading bytes into `scratch` that were not
  accepted by the staging `File`, `consumed` reflects the read bytes,
  `pending` reports the unaccepted suffix length, and `write_atomic_from`
  discards the scratch tail without retrying or resuming.
- **No source snapshot**: `write_atomic_from` reads from `Reader` sequentially as
  supplied and does not snapshot a concurrently changing source.
- **No durability claim**: `File::flush()` invokes `std::fflush`, not `fsync`,
  `FlushFileBuffers`, or directory synchronization. `committed == true` reports
  completion of the native namespace replacement, not power-loss durability.
- **Trusted directory assumption**: Same-directory staging and path-based
  cleanup assume a trusted parent directory.

## Module and backend integration

No new native wrapper or `.ipp`/`.cpp` backend file is introduced; the header
reuses `detail::atomic_replace_native` from `atomic.hpp` and `TemporaryFile`
from `temporary.hpp`. No platform headers enter `atomic_stream.hpp`.

Includes in `support/cx/fs/atomic_stream.hpp` are guarded by
`#ifndef CX_FS_BUILDING_MODULE`. Parent integration should include
`fs/atomic_stream.hpp` from `support/cx/fs.hpp` after `fs/atomic.hpp` and
`fs/temporary.hpp`. Required standard headers (`<concepts>`, `<cstddef>`,
`<cstdint>`, `<expected>`, `<optional>`, `<string_view>`, `<utility>`) and
exported `cx.core` transfer symbols are already provided by
`support/cx/fs.cppm`.

## Example

`examples/core-atomic-stream/main.cpp` copies a caller-provided source file to
a destination path through `cx::fs::write_atomic_from` using a 512-byte stack
scratch buffer.

## Verification status

This implementation is explicitly untested. No tests, builds, compiles, or
validation commands were run for this change.
