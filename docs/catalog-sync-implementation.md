# Catalog Sync Implementation (`ROADMAP 01.22`)

## Overview

`cx::upstream_native::sync_catalog` in `src/catalog_sync.cpp` implements catalog synchronization for both explicit local catalog directories and HTTPS manifest base URLs under `SyncOptions` (`bounds`, `replace`, `offline`).

## Source Classification & Offline Policy

- **Local directory source**: Strings without a multi-character URI scheme (preserving Windows drive prefixes such as `C:\`) are validated as existing directories and delegated directly to `import_catalog(local_source, store, StoreOptions{opt.bounds, opt.replace})`. Local sync succeeds when `opt.offline` is `true`.
- **Non-HTTPS schemes**: Any URI scheme other than `https` (for example `http://`, `file://`, `ftp://`) is rejected with `cx::fail("catalog.sync.scheme", ...)`.
- **HTTPS manifest base URL**: Rejected immediately with `cx::fail("catalog.sync.offline", ...)` when `opt.offline` is `true`. Validated to reject control characters, whitespace, embedded credentials (`@` in authority), query strings (`?`), fragments (`#`), backslashes, and invalid ports.

## Remote Staging, Transport & Bounds

1. **Owned staging**: A unique `.sync-staging-<ticks>-<seq>` directory is created under `store` with `fs::create_directory` and guarded by an RAII `StagingGuard`. On any error (or completion), only the owned staging directory is removed; existing `store` contents are never destroyed before a validated import.
2. **Transport**: Fetches `<base_url>/manifest.json` and each `<base_url>/<shard_rel_path>` via `cx::download({url}, target, "")` using a single URL and an empty integrity parameter (no hash utilities are invoked; any recorded digest strings in the manifest remain opaque data).
3. **Path containment & reparse refusal**:
   - Shard references must be non-empty relative POSIX paths with no control chars, whitespace, credentials (`@`), schemes/drives (`:`), queries (`?`), fragments (`#`), backslashes (`\`), percent escapes (`%`), empty segments, `.` or `..` segments, Windows reserved device names, or `manifest.json` overwrite attempts.
   - Before writing any staged file, every path component from `store` and `staging_dir` down to the parent directory is verified via `fs::symlink_status` to be a real directory (`!is_symlink`, `file_type::directory`), canonicalized parent containment inside `staging_dir` is checked, and the target path must not already exist.
4. **Bounds enforcement**:
   - `Bounds::max_manifest_bytes` is enforced on the staged manifest file size and bounded read stream.
   - `Bounds::max_depth` is enforced on both JSON nesting depth and shard path segment depth.
   - `Bounds::max_shard_bytes`, `Bounds::max_expanded_bytes` (when declared), `Bounds::max_records` (when declared or inline), and `Bounds::max_total_bytes` (manifest + all downloaded shards) are enforced with overflow-safe accounting.
5. **Preserved metadata & import**: After all declared shards are staged, `import_catalog(staging.dir, store, StoreOptions{opt.bounds, opt.replace})` imports the staged catalog while preserving `snapshot`, `coverage`, and `metadata_only` fields from the manifest and reporting `source`, `transport`, `offline`, `manifest_bytes`, `shard_count`, and `total_bytes`.

## Status & Limitations

- Source is uncompiled and untested in this environment.
- `cx::download` does not accept a streaming byte cap in its signature, so `Bounds::max_manifest_bytes`, `Bounds::max_shard_bytes`, and `Bounds::max_total_bytes` are enforced against declared metadata prior to download and verified on disk immediately after each download completes.
