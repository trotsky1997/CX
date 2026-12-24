# Catalog Incremental Update (`update_catalog`)

## Overview

`cx::upstream_native::update_catalog(const Catalog& base, const Json& delta, const string& snapshot_id, const Bounds& bounds)` implements incremental catalog updates for ROADMAP 01.21 without mutating `base`.

## Delta Contract

`delta` is an explicit JSON object:

```json
{
  "added": [ { "id": "..." } ],
  "changed": [ { "id": "..." } ],
  "removed": [ "id" ],
  "withdrawn": [ "id" ],
  "sources": [],
  "coverage": {}
}
```

- `added`, `changed`, `removed`, and `withdrawn` are optional arrays (treated as empty when omitted; rejected if non-array).
- `sources` (optional array or object) replaces `manifest["sources"]` when supplied; omitted `sources` leaves existing manifest sources untouched.
- `coverage` (optional object) merges supplementary metadata into `coverage` while counts, active/withdrawn totals, providers, registries, snapshot label, and delta counters are recomputed truthfully from the resulting records.

## Record Identity and Preservation

- Exact observed string `id` values are required on all records in `base.records`, `delta.added`, and `delta.changed`; no digest or synthetic IDs are generated.
- All record fields (including `conditions`, `raw`, `capability`, `provider`, `registry`, `name`, `version`, and custom fields) are preserved verbatim.
- Metadata-only deltas (empty `added`, `changed`, `removed`, `withdrawn`) leave all records and their ordering untouched while updating the snapshot label, optional sources, and coverage.

## Deletion vs. Withdrawal

- `removed`: deletes the record from `result.records` and removes the ID from `manifest["withdrawn"]`.
- `withdrawn`: retains the record in place in `result.records` with its original fields preserved and marks it with `"withdrawn": true`, `"status": "withdrawn"`, and `"withdrawn_snapshot": snapshot_id`, while recording the ID in sorted `manifest["withdrawn"]`.

## Conflict and Error Detection (`cx::fail`)

- `catalog_update_invalid_snapshot`: empty or whitespace-only `snapshot_id`.
- `catalog_update_invalid_delta`: non-object `delta`, invalid section types, or invalid `sources`/`coverage` types.
- `catalog_invalid_base` / `catalog_invalid_manifest` / `catalog_invalid_record`: invalid `base` structure, missing/empty record `id`, or non-string metadata fields.
- `catalog_duplicate_record`: duplicate `id` already present in `base.records`.
- `catalog_update_duplicate`: duplicate `id` within a delta section, adding an already-existing `id`, or withdrawing an already-withdrawn `id`.
- `catalog_update_absent`: changing, removing, or withdrawing an `id` absent from `base`.
- `catalog_update_conflict`: same `id` appearing across multiple delta sections (`added`, `changed`, `removed`, `withdrawn`).
- `catalog_bounds_exceeded`: `Bounds` exceeded (`max_depth`, `max_records`, `max_shard_bytes`, `max_manifest_bytes`, `max_expanded_bytes`, `max_total_bytes`), checked prior to growing `result.records`.

## Ordering Guarantees

- Surviving original records (unchanged, in-place changed, and newly withdrawn) retain their exact original relative order from `base.records`.
- Newly `added` records are appended after existing records in deterministic lexicographical `id` order using ordered `std::map` storage (no hash utilities).
