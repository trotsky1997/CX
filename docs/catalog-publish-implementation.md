# Catalog Publication Implementation (`ROADMAP 01.21`)

Status: source uncompiled and untested.

## Overview

`cx::upstream_native::publish_catalog(const Catalog& catalog, const Path& destination, const StoreOptions& options)` in `src/catalog_publish.cpp` publishes an existing local catalog snapshot to `destination` without creating new digests or manufacturing a new snapshot identifier.

## Behavior

1. **Bounds and manifest checks**:
   - Validates `Bounds` (`max_manifest_bytes`, `max_total_bytes`, `max_depth`, `max_records`, `max_shard_bytes`).
   - Requires `catalog.manifest` to be a JSON object within `max_depth` and extracts the existing snapshot identifier from `snapshot_id`, `snapshot`, or `id`.
   - Preserves `manifest.json` and any recorded digest strings opaquely without computing, validating, or rewriting hashes.

2. **Path containment and symlink/reparse protection**:
   - Walks existing prefixes of `catalog.root` and `destination` using `std::filesystem::symlink_status`, rejecting symlinks, non-directory reparse points, and ambiguous `..` traversals over missing directories.
   - Rejects `destination` if its lexical and canonical prefixes diverge, if `destination` is equal to or within `catalog.root`, or if `destination` encloses `catalog.root`.
   - Validates referenced shard paths from `manifest["shards"]` (with fallback to `chunks`, `parts`, `files`) as bounded safe relative paths (no empty segments, `.` or `..`, leading separators, control/reserved characters, Windows device names, `manifest.json` overwrite, or depth exceeding `max_depth`).

3. **Byte-for-byte staging, atomic commit, and rollback**:
   - Copies `manifest.json` and deduplicated shard files byte-for-byte via binary `std::ifstream`/`std::ofstream` into a unique sibling staging directory in `destination.parent_path()`, enforcing `max_manifest_bytes`, `max_shard_bytes`, and `max_total_bytes`.
   - Leaves any existing snapshot at `destination` untouched during staging; RAII cleanup removes staging on failure.
   - Rejects an existing `destination` when `options.replace` is `false`.
   - When `options.replace` is `true`, moves the existing `destination` directory to a unique sibling backup, renames staging into `destination`, and restores the backup if the commit rename fails.

4. **Return payload (metadata-only)**:
   - Returns JSON with `path`, `source`, `snapshot`, `snapshot_id`, `coverage`, `replaced`, `shard_count`, and `total_bytes` (no `records` array).
