# Native Upstream Ingest Catalog Loader (`cx-upstream-ingest/1`)

`cx::upstream_native::load_ingest_catalog` loads local `cx-upstream-ingest/1` collection outputs directly into the native `cx::upstream_native::Catalog` query model without invoking external schemas, source acquisition, or cryptographic digest computation.

## Input Discovery and Manifest Validation

- Accepts either a direct path to a regular manifest file or a directory containing one of `ingest.json`, `upstream-ingest.json`, `cx-upstream-ingest.json`, `manifest.json`, or `catalog.json`.
- Rejects symbolic links on the root path, manifest file, intermediate directories, and input data files.
- Validates the manifest strictly against `schema/upstream-ingest.schema.json` (`format: "cx-upstream-ingest/1"`, `schema: 1`, `additionalProperties: false`, source ID pattern `^[a-z0-9][a-z0-9._-]{0,127}$`, snapshot markers, coverage fields, optional `bounds`, and optional `sharding`).

## Path Safety and Resource Bounds

- Input paths in `sources[].files` must be non-empty relative POSIX-style paths without leading/trailing `/`, empty segments, `.` or `..` segments, backslashes, `:` characters, or control bytes.
- Every path segment is checked with `std::filesystem::symlink_status` so no symlinks or non-regular files can be traversed or read.
- Caller `Bounds` (`max_manifest_bytes`, `max_shard_bytes`, `max_expanded_bytes`, `max_total_bytes`, `max_records`, `max_depth`) are combined with manifest-declared `bounds` (taking the stricter limit) and enforced during file reading, gzip decompression (`decode_catalog_gzip`), JSON depth pre-validation, and JSONL line parsing.

## Record Normalization and Observation-Only Policy

- Reads uncompressed JSONL files and gzip-compressed JSONL files (controlled by manifest `compression` or `.gz` suffix when `compression` is omitted) via `decode_catalog_gzip`.
- Accepts both raw `cx-package/1` records and pre-wrapped `cx-upstream-record/1` records.
- Retains all raw package metadata (`locator`, `source`, `dependencies`, `releases`, `provenance`, conditions, recipes, and provider-specific fields) and preserves any existing `recordSha256` opaquely without computing or verifying digests.
- Builds provider-qualified `identity` (`provider`, `registry`, `name`, `version`, `revision`, `variant`) and `sourceIds` without merging records across providers or sources.
- Preserves observed original `id` values when present; otherwise assigns a deterministic local ordinal ID of the form `ingest:<sourceId>:<1-based-ordinal>`.
- Forces `capability` to `"metadata-only"` on every record and sets `observationOnly: true` / `allowConsumption: false` on the synthesized catalog manifest.

## Truthful Coverage and Partial State

- Aggregates per-source `coverage` (`complete`, `partial`, `blocked`, `sample`, `scope`, `currentCatalog`, `historicalVersions`, `targets`, `truncated`, `expectedRecords`, `expectedPackages`, `gaps`, `errors`) into `Catalog.coverage` and `Catalog.manifest["coverage"]`.
- Downgrades aggregate status to `partial` and marks `truncated: true` if any source reports `partial`, `truncated`, mixed coverage, or fewer observed records than `expectedRecords`.
- Records effective and observed byte/record/shard counts truthfully in `Catalog.manifest["bounds"]` and per-file metadata in `Catalog.manifest["shards"]`.
