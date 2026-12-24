# CX Core synchronous atomic replacement

`support/cx/fs/atomic.hpp` adds `cx::fs::write_atomic(const Path &, Bytes)` and
overloads for `TextView`, `const Text &`, `const Buffer &`, and bounded `char`
arrays. The call is synchronous and returns
`Result<AtomicWriteReport, AtomicWriteError>`.

## Operation

The implementation rejects an empty target, a target without a filename, and
lexical `.` or `..` target names before staging begins. It constructs a
same-directory staging name from the target filename, the local process ID,
and an atomic in-process sequence. It makes at most 32 exclusive
`open_write(..., WriteMode::create_new)` attempts. Because `FileError` does not
expose an OS collision category, each failed exclusive open consumes one
bounded attempt; the last `FileError` is retained if no attempt succeeds.
There is no existence check before creation.

The accepted payload is written with `io::write_all` or `io::write_text`, then
the staging stream is flushed and closed. Only after close succeeds does the
backend replace the target with one native operation: POSIX `rename`, or
Windows `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING` and without
`MOVEFILE_COPY_ALLOWED`. There is no copy or truncate fallback. Closing first
also lets the Windows C runtime stream release its handle before replacement.

`Bytes` and `Buffer` payloads are binary. `TextView` and `Text` preserve their
validated UTF-8 bytes, including embedded NUL. A bounded character array drops
one final terminator, retains interior NUL bytes, and validates UTF-8 before
any staging file is opened.

## Progress and errors

`AtomicWriteProgress` reports the confirmed byte prefix accepted by the
staging `File`, whether that count is known, and whether replacement committed.
Accepted bytes describe stream acceptance; they do not describe durable media.
A successful report has `committed() == true`. A write, flush, close, or
commit error reports `committed == false`. If `io::write_all` observes an
impossible writer count, the progress record keeps the preceding confirmed
prefix and marks its byte count unknown.

`AtomicWriteError` contains a path-free primary cause and up to two additional
causes. The primary cause retains the typed `FileError`, transfer failure,
native operation/code, or pre-I/O path/text validation error. If a failure
happens while the staging file is open, the implementation attempts one
explicit close and then removes only the staging path created by this call.
Close and removal failures are kept as additional causes, while the original
failure remains primary. A failed native replacement is reported as a commit
failure; replacement is not reported as committed. Cleanup uses `unlink` or
`DeleteFileW` on only the owned staging entry and never recursively deletes.

## Boundary

The staging file is placed beside the target so the native replacement stays
within one directory and filesystem. The API is intended for trusted target
directories. It is path based and does not anchor lookups to a directory
handle, prevent an attacker from changing directory entries or redirections,
or promise race freedom in an attacker-controlled directory. Atomic visibility
also does not prevent lost updates from concurrent writers.

The operation does not call `fsync`, `FlushFileBuffers`, or a directory sync.
It provides atomic namespace visibility where the native filesystem operation
supports replacement; it does not promise power-loss durability or persistence
of the directory entry. If a native replacement call fails, the API reports a
commit error and does not claim success.

All native process-ID, replace, and cleanup calls are out-of-line in
`atomic_native.ipp`; platform headers do not enter `atomic.hpp`. The ordinary
backend wrapper is `atomic_native.cpp`. The same `.ipp` can be included by the
parent project's named-module backend.

## Example

`examples/core-atomic-write/main.cpp` takes a user-selected UTF-8 path and
replaces its contents with a short UTF-8 message through `write_atomic`.

## Verification status

This implementation is explicitly untested. No tests, builds, compiles, or
validation commands were run for this change.
