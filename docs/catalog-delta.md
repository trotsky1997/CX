# Upstream Catalog Delta Producer and Applier (`cx-upstream-catalog-delta/1`)

> [!IMPORTANT]
> **Implementation Status (Code-Only / Untested):** [`tools/catalog_delta.py`](../tools/catalog_delta.py) is newly implemented code for ROADMAP `01.21` and has **not** been executed, compiled, or tested yet. No tests, runtime checks, hash verifications, or cross-platform validations have been run.

This document specifies the maintainer-side metadata catalog delta creation, validation, inspection, and atomic application workflow implemented in [`tools/catalog_delta.py`](../tools/catalog_delta.py) on top of [`tools/upstream_catalog.py`](../tools/upstream_catalog.py).

## Exact Supported Scope

What [`tools/catalog_delta.py`](../tools/catalog_delta.py) implements in code:

- **Fixed local producer inputs only**: Accepts explicit `--prev` and `--next` (or `--base` and `--delta`) local [`cx-upstream-catalog/1`](upstream-catalog.md) snapshot directories produced by [`tools/upstream_catalog.py`](../tools/upstream_catalog.py). Does not crawl upstreams, perform network requests, consume package payloads, or execute recipes/installers.
- **Provider-qualified coordinate matching**: Matches records strictly by `(id, identity)` where `identity` is `(provider, registry, name, version, revision, variant)` and `id` is `sha256(canonical_json(identity))`. Never infers cross-registry aliases or merges same-name packages across providers or registries.
- **Deterministic delta operations**:
  - `added`: record present in `next` and absent in `prev`.
  - `changed`: record present in both `prev` and `next` with canonical structural differences (`package`, `capability`, or `sourceIds`), reporting sorted `changedFields`.
  - `tombstone`: record present in `prev` and absent in `next` when the `(provider, registry)` is covered by a `complete`, non-truncated `currentCatalog: true` source in `next` with no gaps/errors (`confirmedWithdrawal: true`, distinguishing `withdrawn-yanked` vs. `deleted-from-complete-source`).
  - `removed`: record present in `prev` and absent in `next` when `(provider, registry)` in `next` is `partial`, `sample`, `truncated`, `blocked`, missing `currentCatalog`, or omitted (`confirmedWithdrawal: false`, `state: "removed-unconfirmed"`), avoiding false claims of upstream withdrawal.
- **Withdrawal, `yanked`, and snapshot label preservation**: Every delta record preserves raw `package.yanked` (including `true`, `false`, or `null` when omitted), raw `package.releases[]` `(version, yanked)` entries, `capability.yanked` transitions (`active`, `yanked-in-place`, `still-yanked`, `unyanked`, `withdrawn-yanked`, `deleted-from-complete-source`, `removed-unconfirmed`), full `previous`/`current` `cx-upstream-record/1` objects, and original per-source `snapshot` anchors and coverage labels under `snapshotLabels`.
- **Honest partial provider coverage propagation**: Summarizes `coveragePropagation` (`scopeBasis: "declared-sources-only"`) across `base` and `target`, tracking `droppedProvidersRegistries`, `addedProvidersRegistries`, per-`(provider, registry)` `deletionSemantics`, and downgrading `effectiveStatus` to `"partial"` whenever either snapshot is partial/truncated or a `(provider, registry)` present in `prev` is dropped or blocked in `next`.
- **Incompatible revision rejection**: Explicitly rejects incompatible snapshot or delta `format`, `schema` revision, `recordFormat`, `packageFormat`, `producer` tool/major version, unsupported compression, directory layout anomalies, source `(provider, registry)` redefinitions for an existing `source.id`, or base snapshot `snapshotId` / `manifestSha256` / `sources` mismatches during `apply`.
- **Bounded reads, interruption-safe source-only state, and atomic publication**:
  - Leaves `--prev`, `--next`, `--base`, and `--delta` source directories read-only and unmodified.
  - Reuses bounded file-descriptor reads (`read_regular_file_bounded`), bounded gzip decompression (`bounded_gzip_decompress`), path/link safety checks (`ensure_not_link`, `validate_relative_posix_path`, `resolve_safe_child`), and strict JSON parsing (`parse_json_bytes`) from [`tools/upstream_catalog.py`](../tools/upstream_catalog.py).
  - Stages delta artifacts (`delta.json`, `delta-records.jsonl[.gz]`) or reconstructed `cx-upstream-catalog/1` snapshots (`catalog.json`, `shards/*.jsonl[.gz]`) into a private sibling `.staging-*` directory with durable file writes, runs full self-validation (`validate_delta` or `upstream_catalog.validate_snapshot`) before promotion, and publishes exclusively via `publish_staged_delta` / `upstream_catalog.publish_staged_snapshot` (returning `"created"` or idempotent `"existing-identical"`, and rejecting with `"immutable"` while preserving any different/corrupt/arbitrary existing target).

What remains outside this tool (separate work):

- Live upstream enumeration/collectors (`01.19`), scheduling/retry/rate-limit orchestration across remote APIs, C++ client sync/query (`01.20`, `01.22`), and end-to-end verification against live snapshots (`01.23`).
- Automated test suites and execution validation for [`tools/catalog_delta.py`](../tools/catalog_delta.py).

## Delta Bundle Layout and Contracts

A published delta directory contains exactly:

| File | Format / Role |
| --- | --- |
| `delta.json` | `cx-upstream-catalog-delta/1` (`schema: 1`) manifest containing `deltaId`, `producer`, `compression`, `bounds`, `base` anchor, `target` anchor (including target `shards[]`), `coveragePropagation`, `summary`, and `recordsFile` metadata (`sha256`, `uncompressedSha256`, sizes, `firstKey`, `lastKey`). |
| `delta-records.jsonl` or `delta-records.jsonl.gz` | Strictly sorted canonical `cx-upstream-delta-record/1` JSONL stream (sorted by `(provider, registry, name, version, canonical(revision), canonical(variant), id)`), using deterministic RFC 1952 gzip when compressed. |

`deltaId` is `sha256(canonical_json(manifest without deltaId))`. No timestamps, host absolute paths, PIDs, or random identifiers are emitted inside `delta.json` or `delta-records.jsonl[.gz]`.

### Default Bounds

| Bound | Default | Purpose |
| --- | ---: | --- |
| `maxManifestBytes` | 32 MiB | Maximum `delta.json` / `catalog.json` read size (raised to `max(prev, next)` when snapshots declare higher bounds, capped at 64 MiB). |
| `maxDeltaFileBytes` | 128 MiB | Maximum on-disk `delta-records.jsonl[.gz]` size (configurable via `--max-delta-bytes` up to 512 MiB). |
| `maxDeltaUncompressedBytes` | 128 MiB | Maximum uncompressed `delta-records` byte size. |
| `maxDeltaEntryBytes` | 3 MiB | Maximum single `cx-upstream-delta-record/1` JSONL line size (at least `3 * maxRecordBytes`). |
| `maxDeltaRecords` | 5,000,000 | Maximum records emitted in a single delta (configurable via `--max-delta-records` up to 10,000,000). |
| `maxRecordBytes` | 1 MiB | Maximum underlying `cx-upstream-record/1` line size. |
| `maxTotalRecords` | 5,000,000 | Maximum total records in reconstructed snapshots. |

## Maintainer CLI

Requires Python 3 and `jsonschema` (Draft 2020-12) via [`tools/upstream_catalog.py`](../tools/upstream_catalog.py). Schema validation is mandatory.

```sh
# Create an immutable metadata delta between two verified snapshot directories
python tools/catalog_delta.py create \
  --prev path/to/snapshot-v1 \
  --next path/to/snapshot-v2 \
  --out path/to/delta-v1-to-v2 \
  --compression gzip

# Optionally lower/adjust delta size or record bounds
python tools/catalog_delta.py create \
  --prev path/to/snapshot-v1 \
  --next path/to/snapshot-v2 \
  --out path/to/delta-v1-to-v2 \
  --max-delta-bytes 67108864 \
  --max-delta-records 1000000

# Cryptographically and structurally validate a delta directory
python tools/catalog_delta.py validate --delta path/to/delta-v1-to-v2

# Inspect delta manifest, base/target anchors, coverage propagation, and summary
python tools/catalog_delta.py inspect --delta path/to/delta-v1-to-v2

# Apply a verified delta to a matching base snapshot and publish the next snapshot atomically
python tools/catalog_delta.py apply \
  --base path/to/snapshot-v1 \
  --delta path/to/delta-v1-to-v2 \
  --out path/to/snapshot-v2-reconstructed
```

All commands write one structured JSON object to stdout and exit `0` on success (`ok: true`) or `1` with `cx-upstream-catalog-delta-error/1` (`ok: false`, `error.code`, `error.message`) on failure. Argument syntax errors follow standard `argparse` stderr / exit `2` behavior.
