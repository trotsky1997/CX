# `cx.fs::glob` implementation

`<cx/fs/glob.hpp>` declares the header-only `cx::fs::glob` operation. Its public signatures are:

```cpp
struct GlobOptions {
    std::size_t max_depth = 64;
    std::size_t max_entries = 100000;
    std::size_t max_matches = 10000;
    std::size_t max_work = 10000000;
};

Result<std::vector<Path>, GlobError>
glob(const Path& root, TextView relative_pattern, GlobOptions options = {});
```

`GlobError` exposes `code_id()`, `has_position()`, `pattern_position()`, `has_fs_error()`, and `fs_error()`. Error codes are `invalid_pattern`, `rooted_pattern`, `invalid_segment`, `pattern_too_large`, `work_limit`, `match_limit`, `invalid_native_encoding`, and `walk_error`. Native walker errors retain the underlying `FsError` and its `std::error_code`. Errors contain no path or pattern text. Pattern positions are UTF-8 byte offsets; native encoding errors identify the entry depth because no lossy path text is produced.

Patterns use relative UTF-8 names and `/` separators. Empty, `.` and `..` segments, backslashes, rooted paths, and drive-prefixed paths are rejected. `*` and `?` match within a segment; `?` consumes one Unicode scalar. A segment exactly equal to `**` matches zero or more path segments. Matching is case-sensitive and uses no locale, regex, shell, tilde, or environment expansion.

The implementation uses `fs::walk` with the supplied depth and entry bounds. That walker descends only into actual directory entries and does not follow symlink directories. The pattern has a 4096-byte limit, and `max_work` bounds entry-by-pattern-segment work. Results are sorted by native path spelling, contain owned paths, and reflect a live walk rather than a snapshot. Standard allocation failures follow the existing Core behavior and may propagate; `Result` does not promise to catch them.

## Integration

The module build must provide the Core path/text and filesystem operations declarations before this header, with the same standard-library facilities as `operations.hpp`: `<algorithm>`, `<cstddef>`, `<cstdint>`, `<expected>`, `<filesystem>`, `<optional>`, `<string_view>`, `<system_error>`, `<utility>`, and `<vector>`. The header's includes are guarded by `CX_FS_BUILDING_MODULE`. No native wrapper is added; traversal is delegated to the existing bounded `walk` API.
