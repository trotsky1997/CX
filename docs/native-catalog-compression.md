# Native Catalog Gzip Decompression

## Status

- **Source status:** Untested (`src/native_catalog_gzip.cpp` was authored without compilation, linking, or runtime execution).
- **Scope:** Implements `cx::upstream_native::decode_catalog_gzip(std::string_view, std::size_t max_expanded)` declared in `src/native_catalog_extensions.hpp`. Wiring into the catalog shard reader is handled separately by the caller.

## Mechanism and Dependencies

- Uses the existing `libarchive` dependency (`<archive.h>`, `<archive_entry.h>`), requiring no new build dependencies, external executables, Python runtime, or network access.
- Enforces narrow private FFI boundaries around each `libarchive` C call, annotated with `[[cx::unsafe("ffi")]]` when `__has_cpp_attribute(cx::unsafe)` is available.
- Manages the `struct archive *` handle with a `std::unique_ptr` deleter calling `archive_read_free` so cleanup executes on all normal returns and exceptions.
- Enables only raw format (`archive_read_support_format_raw`) and gzip filter (`archive_read_support_filter_gzip`), requiring `ARCHIVE_OK` from both so missing built-in capability or `ARCHIVE_WARN` external-program fallbacks fail immediately.
- Opens the caller-provided compressed shard bytes in memory via `archive_read_open_memory`.
- Inspects the active filter chain via `archive_filter_count` and `archive_filter_code` to confirm exactly one `ARCHIVE_FILTER_GZIP` filter and only `ARCHIVE_FILTER_NONE` otherwise, rejecting uncompressed or multi-layered input under the raw format.
- Reads the single raw entry header, streams decompressed bytes in 64 KiB (`65536`-byte) chunks, confirms a subsequent `archive_read_next_header` returns `ARCHIVE_EOF`, and confirms `archive_read_close` returns `ARCHIVE_OK`.
- Does not pre-reserve output capacity from untrusted gzip trailer lengths and performs no hash or digest computation/verification (recorded `recordSha256` values remain opaque in the catalog model).

## Actual Bounds

`decode_catalog_gzip` directly enforces:

- **Non-empty compressed input:** Rejects an empty `std::string_view` before calling `archive_read_open_memory`.
- **Chunk size:** Fixed `65536`-byte (`64 KiB`) stack scratch buffer per `archive_read_data` call.
- **Expanded output limit (`max_expanded`):** At each read step, requests at most `min(65536, remaining + 1)` bytes; if decompressed output exceeds `max_expanded` by even one byte, decompression fails immediately before appending to the output string.

Caller-enforced `cx::upstream_native::Bounds` defaults (`src/native_catalog.hpp`) remain the responsibility of the catalog reader:

- `max_manifest_bytes`: `8 * 1024 * 1024` (8 MiB)
- `max_shard_bytes`: `64 * 1024 * 1024` (64 MiB) — bounds compressed shard input before passing to `decode_catalog_gzip`
- `max_expanded_bytes`: `128 * 1024 * 1024` (128 MiB) — intended upper bound passed as `max_expanded`
- `max_total_bytes`: `512 * 1024 * 1024` (512 MiB) — cumulative budget across catalog manifest and shards
- `max_records`: `500000`
- `max_depth`: `64`

## Error Semantics

- Compression, capability, format, filter, trailing-entry, and expanded-size errors throw `cx::internal::Failure` via `fail(1, ...)` with plain fixed string messages (no interpolated `libarchive` error strings or input data).
- Standard allocation failures (such as `std::bad_alloc` from `std::string` growth or a null return from `archive_read_new()`) propagate to the caller.
