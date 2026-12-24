# Core 18.5 temporary ownership implementation

`<cx/fs/temporary.hpp>` adds move-only `cx::fs::TemporaryFile` and
`cx::fs::TemporaryDirectory`. Include the header from the filesystem module;
when compiling it as a module, define `CX_FS_BUILDING_MODULE` so its includes
are supplied by the module's standard-header/import section. Required standard
headers are `<atomic>`, `<chrono>`, `<cstdint>`, `<expected>`,
`<filesystem>`, `<string>`, `<string_view>`, `<system_error>`, and `<utility>`.
It also requires the existing `<cx/fs/file.hpp>` API.

## API

```cpp
Result<TemporaryFile, TemporaryError>
TemporaryFile::create(const Path& trusted_parent,
                      std::string_view prefix = "cx-tmp");
File& TemporaryFile::file() & noexcept;
const Path& TemporaryFile::path() const & noexcept;
Result<void, TemporaryError> TemporaryFile::close_and_remove() &;
const Path& TemporaryFile::keep() & noexcept;
Path TemporaryFile::release() & noexcept;

Result<TemporaryDirectory, TemporaryError>
TemporaryDirectory::create(const Path& trusted_parent,
                           std::string_view prefix = "cx-tmp");
const Path& TemporaryDirectory::path() const & noexcept;
Result<void, TemporaryError> TemporaryDirectory::remove() &;
const Path& TemporaryDirectory::keep() & noexcept;
Path TemporaryDirectory::release() & noexcept;
```

Rvalue accessors/actions that would borrow or change ownership are deleted.
Both owners are move-constructible, have deleted move assignment, and expose
`owns_file()` / `owns_directory()`. Deleted move assignment prevents an
unreportable cleanup failure from losing the destination's previous owned path.
Factories reject empty/non-directory parents and empty prefixes, embedded NUL,
or slash/backslash in prefixes. They attempt at most 64 distinct names composed
from a steady-clock tick count and atomic counter. File creation uses
`open_write(path, WriteMode::create_new)`; directory creation uses atomic
`std::filesystem::create_directory`. A collision retries. Names are not
cryptographic or unpredictable.

`TemporaryFile::close_and_remove()` explicitly closes the stream, then removes
the owned path. It reports close or removal errors, never retries a close, and
keeps ownership active if removal fails so it can be retried. Successful
removal ends ownership. Destruction is best-effort cleanup. `keep()` disables
path cleanup while the file owner continues to close its stream at destruction.
`release()` disables path cleanup and transfers the `Path`; the file stream
still closes when the wrapper is destroyed. Moved-from objects are inactive.

`TemporaryDirectory::remove()` uses nonrecursive `std::filesystem::remove` and
reports errors (including a nonempty directory); on failure ownership remains
active for retry. Destruction attempts the same empty-directory removal and
ignores errors. `keep()` disables cleanup and returns a borrowed path;
`release()` disables cleanup and transfers the path. Neither type recursively
deletes contents.

These owners assume the caller supplied a trusted parent directory. Path based
cleanup cannot promise race-free identity protection if an attacker can replace
entries in that directory. `TemporaryError` carries a stable operation and
reason plus a native `std::error_code` when available. Allocation failures
follow the existing Core and standard-library behavior; `Result` does not claim
to catch them. No native wrapper or platform header is introduced.

## Integration

The parent integration owns umbrella/module manifests and roadmap edits. Add
`temporary.hpp` to the filesystem module's public header list and re-export
`cx::fs::TemporaryFile`, `cx::fs::TemporaryDirectory`, and
`cx::fs::TemporaryError` where that module maintains named exports. Its module
standard-header block must provide the headers listed above; the public header
gates its includes on `CX_FS_BUILDING_MODULE`.
