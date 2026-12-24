# File explicit-offset reads and bounded regions

The implementation is split into the public `support/cx/fs/file.hpp` API and
the private native implementation in `file_random.ipp`, included by the
two-translation-unit wrapper `file_random.cpp`. Integrators must add
`file_random.cpp` to the cx.fs compiled implementation and export
`support/cx/fs/region.hpp` from the cx.fs module/umbrella. No platform headers
are exposed in either public header.

`File::read_at(std::uint64_t offset, MutableBytes destination) &` returns
`Result<io::Read, FileError>`; both rvalue-qualified forms are deleted. It
checks open/read mode and the latched error before considering an empty span.
An empty span does no native read. Successful calls leave the sequential
cursor unchanged. POSIX uses `pread` only after verifying a regular file and
representable `off_t`; Windows saves, seeks, reads, and restores through stdio.
Windows use must be serialized and does not isolate concurrent cursor access.
Restore failure is latched and reported as `read_at_failed`. A positive
confirmed prefix is returned even when a native read also reports an error;
the error is latched for the next request.

`region(File&&, std::uint64_t offset, std::uint64_t length)` returns
`Result<FileRegion, RegionError>`. It checks open/read mode, prior latched
error, and addition overflow before moving the file. `FileRegion` owns the
file, exposes `length()`, `position()`, `remaining()`, and
`read_some(MutableBytes) & -> Result<io::Read, RegionError>`, plus
`close() & -> Result<void, RegionError>`. Region reads are capped to remaining
bytes and advance only by confirmed bytes. `RegionError::confirmed_bytes()`
preserves bytes delivered by a call that also detects early EOF. The range is
not a snapshot and does not guarantee stable content under external mutation.

Required module standard headers for `file_random.ipp`: `<algorithm>`,
`<cstdint>`, `<cstdio>`, `<expected>`, `<limits>`, `<type_traits>`, and
`<utility>` on Windows; POSIX additionally requires `<sys/stat.h>`,
`<sys/types.h>`, and `<unistd.h>`. `region.hpp` requires `<algorithm>`,
`<cstdint>`, `<limits>`, and `<utility>` plus the existing File dependencies.
No new public native wrappers or raw handles were added; its private FFI calls
are `fileno`, `fstat`, `pread` on POSIX and stdio cursor/read calls on Windows.
