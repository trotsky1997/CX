# S35 Native bounded local filesystem and atomic replacement

The selected optional public `<cx/fs.hpp>` includes the actual
`<cx/system/filesystem.hpp>` implementation. It uses the selected
Native Linux x86-64 runtime C ABI in `<cxc/system.h>` and existing
actual ByteBuffer. No hosted filesystem/stdio, shell command,
external compiler or fallback. Historic larger filesystem surface
(watch, mappings, arbitrary trees, etc.) is not the admitted S35
Native surface. Basic header-only Core S34 remains separate.

`LeafName` owns a portable ASCII single component, length1..63,
letters/digits/dot/underscore/hyphen only, rejecting '.'/'..',
slash, NUL, excess length and invalid octets. No truncation; failed
assignment retains prior name. `LocalDirectory` explicitly opens
current working directory or one validated child from it and pins
the directory descriptor. Under the caller-owned task-local
directory contract, subsequent opens, rename and unlink use
validated leaf components relative to that pinned descriptor.
No public borrowed fd or raw buffer pointer; move-only ownership
closes each acquired descriptor once. No claim of protecting a
directory against hostile concurrent mutation or arbitrary absolute
path traversal.

Read checks a regular file and nofollow in the native ABI, loops
bounded partial reads with EINTR handling, reads at most destination
logical capacity plus one probe byte, and publishes only after EOF
and successful close. Output retains previous bytes and capacity
on failure. Atomic replacement requires distinct valid target and
caller-selected temporary leaf. Exclusive creation prevents taking
over an existing temporary file; write actual bounded bytes, sync
temporary file, close, rename within the selected directory, then
sync directory. Prepublication failure closes/removes only the
temporary actually acquired by the current call. Cleanup errors
are surfaced separately, not hidden. Rename success publishes the
new target; later directory fsync failure means durability uncertain,
not a claim old target was restored. Work records actual calls,
bytes and publication/durability, with positive Linux errno only
when supplied by real ABI. Bounded attempts avoid unbounded retries.

Primary Linux system-call references:
[open/openat](https://man7.org/linux/man-pages/man2/open.2.html),
[read](https://man7.org/linux/man-pages/man2/read.2.html),
[write](https://man7.org/linux/man-pages/man2/write.2.html),
[close](https://man7.org/linux/man-pages/man2/close.2.html),
[rename/renameat](https://man7.org/linux/man-pages/man2/rename.2.html),
[fsync](https://man7.org/linux/man-pages/man2/fsync.2.html).
These distinguish file descriptor ownership/partial I/O, atomic
publication and file-vs-directory durability. The current OS ABI
is ordinary Native; no unchecked external body is called a Strict
proof and no arbitrary concurrency/remote filesystem guarantee.

Current source consumption explicitly uses the actual task-owned CX
support include root and installed S35 system component. The separate
system profile does not pretend to install the previous Core component;
actual dependency facts prove the selected authored CX headers and
the genuine installed runtime header. The independent unit tests
valid/invalid path names, moved directory ownership, missing and
nonregular/symlink read refusal, bounded output/one extra byte probe,
genuine create/update/empty replacement and durability, preexisting
temp preservation, failed symlink/nonregular replacement cleanup,
and retained task-local outputs. The runner observes the actual
syscalls and final physical local files. A separate actual Strict
external OS call must be refused with no object or execution.

Actual independent task-local unit and syscall trace pending.

Reproduce:
    python3 tests/s35_native_filesystem_cli.py --cxc ACTUAL_INSTALLED_SYSTEM_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
