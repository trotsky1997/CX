# CX Core filesystem operations

**Status: implementation added; untested.** This header-only API is in
`<cx/fs/operations.hpp>` and the `cx.fs` module surface. It uses an owning
`cx::Path`, `cx::Result`, and `std::filesystem` error-code overloads. It does
not expose native handles or include a content identity or timestamp guarantee.

## Metadata and path operations

`cx::fs::stat(path, policy)` returns `Result<Metadata, FsError>`. `Metadata`
contains `kind`, optional `size`, and `permissions`. Size is set only for a
regular file. `LinkPolicy::follow` reports the target; `LinkPolicy::no_follow`
uses `symlink_status` and reports a symlink entry itself. Following a dangling
symlink reports `not_found`; no-follow reports its symlink metadata.

`cx::fs::exists(path)` follows symlinks. It returns `false` when the path or a
symlink target is not found, including a dangling symlink. Permission failures
and other native errors are returned as `FsError`; they are not converted to
`false`.

`mkdirs(path)` creates missing directory components. `rename(from, to)` passes
directly to `std::filesystem::rename`. Existing-target behavior follows the
standard library and host filesystem, so callers must not assume one universal
replace policy. `remove_file(path)` removes one non-directory entry, including
a symlink entry. `remove_empty_dir(path)` rejects symlinks and non-directories
and succeeds only when the directory is empty. Neither removal operation is
recursive.

`FsError` owns a stable reason and operation identifier. It stores no path or
input bytes. If a native call returned an error code, `native_error()` retains
that `std::error_code`; library-level rejections have an empty native error.
Allocation exceptions from `std::filesystem`, `Path`, or standard containers
propagate normally.

These operations use trusted local paths. For `remove_file` and
`remove_empty_dir`, type inspection happens before removal and is not an
atomic, race-free check. A concurrent filesystem change can affect the action
after inspection. The API makes no path-confinement or sandbox claim.

## Bounded directory walking

Call `walk(root, options)` to obtain a move-only `DirectoryWalker`. Each
`next()` call returns `Result<std::optional<DirectoryEntry>, FsError>`; a
present entry owns its `Path` and reports its `FileKind` and `depth`.

```cpp
auto root = cx::Path::from_utf8(".");
if (!root) return 1;

auto walker = cx::fs::walk(
    *root, {.recursive = true, .max_depth = 64, .max_entries = 100000});
if (!walker) return 2;

for (;;) {
    auto next = walker->next();
    if (!next) return 3;
    if (!*next) break;
    const auto &entry = **next;
    // Use entry.path, entry.kind, and entry.depth.
}
```

The root is not yielded. Direct children have depth 1. `recursive` defaults to
false; when enabled, traversal descends into actual directories only. The root
itself is checked without following symlinks, and each entry is classified
with `symlink_status`, so symlink directories are not descended into. The
default limits are depth 64 and 100000 yielded entries.

`max_depth` is the deepest entry depth that may be yielded. A directory at the
depth limit is yielded, then its contents are checked: a nonempty directory
causes `depth_limit` on the next call, while an empty one does not. With a
zero depth limit, an empty root reaches EOF and a root with entries reports
`depth_limit`. `max_entries` counts every yielded kind. The walker reports
`entry_limit` only after it discovers another entry beyond the limit; if the
last allowed entry was also the last entry, the next call returns EOF.

Traversal is incremental, unsorted, and does not materialize the directory
tree. An enumeration, status, or bound error is returned once and makes the
walker terminal; later calls return EOF. Directory contents can change while
walking, so results are live observations rather than a snapshot. As with the
other operations, trusted local paths are assumed and concurrent changes can
race with inspection or descent.

See [`examples/core-directory/main.cpp`](../../examples/core-directory/main.cpp)
for a small listing program.

## Module dependencies

When the header is textually included for `cx.fs`, define
`CX_FS_BUILDING_MODULE`, put the standard declarations in the module's global
fragment, and import `cx.core` as the existing filesystem module does. This
header needs `<cstddef>`, `<cstdint>`, `<expected>`, `<filesystem>`,
`<optional>`, `<string_view>`, `<system_error>`, `<utility>`, and `<vector>`.

No tests or compilation were run for this implementation.
