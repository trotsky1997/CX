# Sharded Offline Catalog Publication and Sync (`cx-catalog-shards/1`)

[`tools/catalog_shards.py`](../tools/catalog_shards.py) advances ROADMAP `01.22`
by sharding a prepared local producer catalog into deterministic, bounded,
RFC 1952 gzip NDJSON shards (`.ndjson.gz`) plus a versioned manifest
(`manifest.json`), and providing offline partition selection, shard loading,
verified queries, and local synchronization with staging and atomic activation.

> **Verification state (not run)**: This implementation and documentation were
> written directly from repository contracts without executing the tool,
> running tests, computing or verifying digests, or testing on any host
> platform. Runtime behavior on Linux and Windows has not yet been executed.

## Scope and Design Boundaries

What this tool **implements**:

- **Prepared local inputs**: Accepts either a `cx-upstream-ingest/1` manifest
  (`ingest.json` + `.jsonl` / `.ndjson` / `.jsonl.gz` / `.ndjson.gz` / `.json`)
  produced by CX provider collectors, or an existing `cx-upstream-catalog/1`
  snapshot (`catalog.json` + `shards/*`) produced by
  [`tools/upstream_catalog.py`](../tools/upstream_catalog.py).
- **Reused producer record representation**: Emits and verifies canonical
  [`cx-upstream-record/1`](../schema/upstream-shard-record.schema.json) lines
  wrapping unmodified [`cx-package/1`](../schema/package.schema.json) records,
  preserving all `metadata-only`, `source`, `binary`, `headers`, `auto-payload`,
  `payload`, and `native-source` capability flags and `recipeExecution: "not-run"`.
- **Metadata separate from payloads**: Only metadata records are sharded, synced,
  and queried. Source archives, Git checkouts, installers, and binary payloads
  remain external (`metadataSeparation.payloadsBundled: false`).
- **Deterministic non-hash partitioning with bounded memory per shard**:
  Records are sorted by
  `(normalizedProvider, normalizedName, provider, registry, name, version, canonical(revision), canonical(variant), id)`
  using an external bucketed run-sort (spilling runs bounded by
  `maxShardUncompressedBytes`) and written to sequential gzip NDJSON shards
  with non-hash paths (`shards/<seq:05d>-<provider>-<start>-<end>.ndjson.gz`).
- **Reader & local synchronization**:
  - `select` performs exact normalized `provider` / `name` (and optional
    `name-prefix`) partition pruning using manifest `firstKey`/`lastKey` bounds.
  - `load` and `query` stream selected (or all) shards one at a time in bounded
    memory, propagating overall and per-source partial/blocked/sample coverage.
  - `sync` performs full offline synchronization from an explicit local release
    directory into a local store (`releases/<catalogId>/` + `active.json`) with
    staging, full bounded verification, and atomic `os.replace` activation.

What this tool **does not** do:

- **No network transport**: No HTTP/Git fetching or remote registry crawling.
- **No cryptographic authenticity guarantees**: SHA-256 and byte-size fields in
  `manifest.json` and shard records detect accidental corruption or local
  mismatch against the manifest only (`metadataSeparation.authenticity` is
  `"none-declared-local-integrity-only"`). No publisher signatures, trust roots,
  or cryptographic origin authenticity are claimed or invented.
- **No C++ client integration or shared manifest edits**: Does not modify
  `cx-index/index.json`, `ROADMAP.md`, `src/`, or existing schemas.
- **No recipe or installer execution**: Maintains `recipeExecution: "not-run"`.

## Versioned Manifest and Store Layout

### Release Directory (`cx-catalog-shards/1`)

```text
<release-dir>/
  manifest.json
  shards/
    00001-<provider>-<start-prefix>-<end-prefix>.ndjson.gz
    00002-<provider>-<start-prefix>-<end-prefix>.ndjson.gz
```

`manifest.json` records:

- `format`: `"cx-catalog-shards/1"`, `schema`: `1`
- `catalogId`: SHA-256 of the canonical JSON manifest excluding `catalogId`
- `producer`: `{"tool": "cx-catalog-shards", "version": "1.0.0"}`
- `recordFormat`: `"cx-upstream-record/1"`, `packageFormat`: `"cx-package/1"`
- `compression`: `"gzip"` (strictly required; other compressions are rejected)
- `partitioning`: `scheme: "normalized-provider-name-ranges/1"`, `keyOrder`, `shardNaming`
- `metadataSeparation`: `metadataOnlySupported: true`, `payloadsBundled: false`, `sourceAndBinaryPayloadsExternal: true`, `authenticity: "none-declared-local-integrity-only"`
- `bounds`: declared limits (`maxManifestBytes`, `maxInputFileBytes`, `maxShardCount`, `maxShardCompressedBytes`, `maxShardUncompressedBytes`, `maxRecordsPerShard`, `maxRecordBytes`, `maxTotalRecords`, `maxExpandedStreamBytes`)
- `coverage`: aggregated coverage (`scopeBasis: "declared-sources-only"`, `status`, per-status counts, `hasTruncatedSources`, `hasBlockedSources`, `hasGaps`, `notes`)
- `summary`: `totalRecords`, `uniquePackages`, `duplicateRecordsCollapsed`, `yankedRecords`, `metadataOnlyRecords`, `shardCount`, `totalCompressedBytes`, `totalUncompressedBytes`, `byProvider`, `byRegistry`, `byCapability`
- `sources[]`: sorted declared sources with `snapshot` coordinates, `coverage`, and `stats`
- `shards[]`: ordered shards (`seq`, `providerSeq`, `id`, `path`, `provider`, `normalizedProvider`, `prefix`, `registries`, `compression`, `recordCount`, `uniquePackages`, `metadataOnlyRecords`, `compressedBytes`, `uncompressedBytes`, `sha256`, `uncompressedSha256`, `firstKey`, `lastKey`)

### Local Synced Store Layout (`cx-catalog-shards-active/1`)

```text
<store-dir>/
  active.json
  releases/
    <catalogId>/
      manifest.json
      shards/*.ndjson.gz
```

`sync` stages a verified copy of `<release-dir>` into `releases/.<catalogId>.staging-*`,
promotes it via exclusive directory rename to `releases/<catalogId>/`, writes the
updated `active.json` (`cx-catalog-shards-active/1`) to `.active.json.staging-*`,
`fsync`s it, and atomically activates it with `os.replace`. Existing active releases
remain untouched if validation or staging fails.

## Enforced Bounds and Failure Rules

| Bound | Default | Hard Cap |
| --- | ---: | ---: |
| `maxManifestBytes` | 32 MiB | 64 MiB |
| `maxInputFileBytes` | 128 MiB | 512 MiB |
| `maxShardCount` | 4,096 | 65,536 |
| `maxShardCompressedBytes` | 4 MiB | 64 MiB |
| `maxShardUncompressedBytes` | 4 MiB | 64 MiB |
| `maxRecordsPerShard` | 5,000 | 200,000 |
| `maxRecordBytes` | 1 MiB | 16 MiB |
| `maxTotalRecords` | 5,000,000 | 10,000,000 |
| `maxExpandedStreamBytes` | 256 MiB | 2 GiB |

- **Streaming & decompression safety**: Compressed `.ndjson.gz` shards are
  decompressed in 64 KiB chunks via `zlib.decompressobj` with `max_length`,
  rejecting decompression bombs, truncated trailers, trailing bytes, blank
  lines, NUL bytes, duplicate JSON keys, non-finite JSON numbers, and single
  lines exceeding `maxRecordBytes` before buffering.
- **Format, compression, and conflict checks**: Rejects unsupported manifest/record
  formats (`format`), unsupported compression (`compression`), duplicate keys with
  conflicting package payloads (`conflict`), unsorted/overlapping shards, host
  absolute paths in snapshot coordinates, symlinks/reparse points, and path
  traversal. Identical duplicate keys collapse deterministically with merged
  sorted `sourceIds`.
- **Coverage propagation**: Contradictory coverage claims (`complete` with
  `truncated=true`, `gaps`, `errors`, or `scope="subset"`) are rejected; partial,
  blocked, or sample source states propagate into `manifest.json`, `active.json`,
  and all `select`/`load`/`query`/`inspect`/`validate` responses.

## Exact CLI Reference

Requires Python 3 and `jsonschema` (Draft 2020-12) for offline schema validation.
All commands write one JSON object to stdout and exit `0` on success or `1` with
`cx-catalog-shards-error/1` (`error.code`, `error.message`) on failure.

```sh
# 1. Shard a prepared local producer catalog (ingest.json, catalog.json, or directory)
python tools/catalog_shards.py shard \
  --input path/to/prepared-catalog \
  --out path/to/shard-release \
  [--max-manifest-bytes N] \
  [--max-input-file-bytes N] \
  [--max-shard-count N] \
  [--max-shard-compressed-bytes N] \
  [--max-shard-uncompressed-bytes N] \
  [--max-records-per-shard N] \
  [--max-record-bytes N] \
  [--max-total-records N] \
  [--max-expanded-stream-bytes N]

# 2. Full local synchronization from an explicit local release directory
python tools/catalog_shards.py sync \
  --release-dir path/to/shard-release \
  --store path/to/local-store

# 3. Select exact provider/name partitions (or --all) from manifest metadata
python tools/catalog_shards.py select \
  (--catalog path/to/shard-release | --store path/to/local-store) \
  [--provider PROVIDER] [--name NAME] [--name-prefix PREFIX] [--all]

# 4. Load verified records from selected or all shards
python tools/catalog_shards.py load \
  (--catalog path/to/shard-release | --store path/to/local-store) \
  [--provider PROVIDER] [--name NAME] [--name-prefix PREFIX] [--all] \
  [--offset N] [--limit N]

# 5. Offline verified query with partition pruning and partial coverage propagation
python tools/catalog_shards.py query \
  (--catalog path/to/shard-release | --store path/to/local-store) \
  [--provider PROVIDER] [--name NAME] [--name-prefix PREFIX] \
  [--query TEXT] [--registry REGISTRY] [--version VERSION] \
  [--target TARGET] [--capability KIND] [--id SHA256] \
  [--exclude-yanked] [--limit N]

# 6. Validate manifest, shards, bounds, coverage, and strict key ordering
python tools/catalog_shards.py validate \
  (--catalog path/to/shard-release | --store path/to/local-store)

# 7. Inspect manifest summary, source coordinates, coverage, and shard inventory
python tools/catalog_shards.py inspect \
  (--catalog path/to/shard-release | --store path/to/local-store)
```
