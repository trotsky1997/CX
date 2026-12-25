# Upstream Catalog Snapshot Producer (`cx-upstream-catalog/1`)

This document defines the maintainer-side bulk ingestion, sharded snapshot contract, validation rules, and offline JSON query interface implemented in [`tools/upstream_catalog.py`](../tools/upstream_catalog.py) for ROADMAP `01.20–01.22`.

The first separate provider collector is now implemented in
[`tools/vcpkg_catalog.py`](../tools/vcpkg_catalog.py); see its
[current-directory contract and evidence scope](vcpkg-catalog.md). It produces
this tool's already-normalized input from pinned Git metadata. The producer
itself still does not enumerate upstreams, and the native C++ catalog client and
other full-provider collectors remain separate work.

## Exact Supported Scope

What this tool **does**:

- Accepts already-normalized `cx-package/1` records produced by CX's existing upstream and native adapters, paired with explicit source snapshot and coverage metadata (`cx-upstream-ingest/1`).
- Strictly validates every input record against [`schema/package.schema.json`](../schema/package.schema.json) (Draft 2020-12 via `jsonschema`) plus provider-specific structural invariants, rejecting malformed, truncated, non-finite, or duplicate-key JSON.
- Preserves all upstream and native fields verbatim, including original revision JSON types, conditional dependencies, `provenance` vs. `sourceProvenance`, source/binary/header/metadata-only distinctions, warnings, and unknown additive provider metadata.
- Namespaces every record by `(provider, registry, name, version, revision, variant)` so unrelated same-name packages across upstreams or registries are never merged automatically.
- Collapses identical duplicates deterministically (preserving sorted `sourceIds`) and rejects conflicting duplicate identities.
- Writes deterministic canonical shards (`.jsonl` or cross-platform deterministic RFC 1952 `.jsonl.gz`) and a self-describing `catalog.json` manifest (`cx-upstream-catalog/1`) with per-shard hashes, compressed/uncompressed byte counts, record counts, key range bounds, per-source snapshot anchors, and truthful coverage reporting.
- Enforces file/record/shard size and count bounds via bounded file-descriptor reads (reading at most `max_bytes + 1` with before/after descriptor identity and metadata checks), rejects path traversal and symlinks/reparse points, self-validates staged output before promotion, and publishes immutable snapshot directories with a single rename so existing directories are never removed, moved away, or overwritten.
- Provides offline cryptographic validation (`validate`), manifest inspection (`inspect`), and verified shard-pruned JSON queries (`query`).

What this tool **does not** do (separate work):

- Does **not** crawl, paginate, or collect full upstream directories across providers (ROADMAP `01.19`).
- Does **not** implement divergent provider parsers or execute upstream recipes/installers. Passing ingestion does not prove a package is buildable or ABI-compatible.
- Does **not** prove that every built-in upstream has been enumerated; `coverage.scopeBasis` is always `"declared-sources-only"`.
- Does **not** modify `cx-index/index.json`, existing native package records, `cx.lock`, `src/main.cpp`, `CMakeLists.txt`, or C++ registry adapters.
- Does **not** add Python or `jsonschema` as a runtime dependency for ordinary CX users; this is a maintainer/release tool only.

## Integration Point with `cx-index`

Existing `cx-index` repositories contain `index.json` (`cx-index/1`) and `sources/`. `src/index.cpp` validates `format`, `packages`, and optional `bindings` strictly and leaves native release immutability and lock files untouched.

A `cx-upstream-catalog/1` snapshot is designed as a **non-breaking immutable sidecar tree** that can live either:

1. Inside a `cx-index` repository/mirror under versioned snapshot directories (for example, `cx-index/upstream/snapshots/<snapshot-id>/catalog.json` + `shards/*.jsonl[.gz]`), or
2. As a standalone synced immutable snapshot directory in a client cache or offline mirror.

When C++ client integration (`01.20`/`01.22`) is wired into `cx`:

- Existing `cx-index/1` readers continue working unchanged with zero migration of native releases or `cx.lock`.
- A separate catalog head/pointer (for example, an additive `upstreamCatalog` object in `cx-index/index.json` or a small atomic-replace head pointer file) selects which immutable snapshot directory is active by `snapshotId` and `manifestSha256`, keeping active readers completely isolated from new snapshot publication.
- Because shards are partitioned by `(provider, registry)` and strictly ordered with `firstKey`/`lastKey` name bounds, C++ clients can fetch `catalog.json` first, prune to matching shards on demand, verify each shard's SHA-256 and bounds before reading, and keep metadata separate from source/binary payloads.

## Versioned Contracts and Schemas

All schemas are standalone Draft 2020-12 documents with no network references:

| Format | Schema | Role |
| --- | --- | --- |
| `cx-package/1` | [`schema/package.schema.json`](../schema/package.schema.json) | Existing normalized package record emitted by CX adapters. |
| `cx-upstream-ingest/1` | [`schema/upstream-ingest.schema.json`](../schema/upstream-ingest.schema.json) | Maintainer input specification binding normalized record files to explicit source snapshot anchors and coverage metadata. |
| `cx-upstream-catalog/1` | [`schema/upstream-catalog.schema.json`](../schema/upstream-catalog.schema.json) | Published snapshot manifest (`catalog.json`) with `snapshotId`, `bounds`, `coverage`, `summary`, `sources[]`, and `shards[]`. |
| `cx-upstream-record/1` | [`schema/upstream-shard-record.schema.json`](../schema/upstream-shard-record.schema.json) | Canonical per-line shard record wrapping the unmodified `cx-package/1` object with `id`, `sourceIds`, `identity`, `capability`, and `recordSha256`. |

### Identity & Variation Namespace

Each shard record's canonical `identity` object is:

```json
{
  "provider": "...",
  "registry": "...",
  "name": "...",
  "version": "...",
  "revision": null,
  "variant": {}
}
```

`id` is `sha256(canonical_json(identity))`.

`variant` extracts non-empty variation discriminators without mutating `package`:

- `target` (`target`, `metadataTarget`, or provider `target` such as `homebrew.target`)
- `variation` (`homebrew.variation`)
- `subdir`, `build`, `buildNumber`, `archiveFormat` (`conda-forge`)
- `architecture` (`winget.selectedArchitecture`, `scoop.selectedArchitecture`, `choco.selectedArchitecture`)
- `conanReference`, `conanPackageId` (`conan`)
- `selectedFeatures` (sorted vcpkg feature selection, if present)
- `payload`, `bottle` (`source.payload`, `source.bottle` — distinguishes source archives vs. Homebrew header bottles vs. portable binaries)
- `adapter` (non-empty adapter override object, if present)
- `sourceCommit` (`sourceProvenance.commit`, if present)
- `explicit` (optional explicit `variant` field, if present)

### Capability Classification

Every shard record reports a truthful `capability` summary derived solely from normalized metadata (`recipeExecution` is always `"not-run"`):

- `native-source`: native `cx-index` or `cx` record with source metadata.
- `source`: upstream record with a source archive/Git reference (`urls`, `git`, `sha256`, or `integrity`) and no binary/header payload override.
- `binary`: `source.payload == "binary"` (e.g. WinGet/Scoop portable executable).
- `headers`: `source.payload == "headers"` (e.g. relocatable Homebrew bottle headers).
- `auto-payload`: `source.payload == "auto"` (e.g. conda-forge archive inspected for headers/consumable artifacts).
- `metadata-only`: `source == null` (or source object with no usable payload/archive metadata).

### Truthful Coverage Rules

Each declared source must supply explicit `snapshot` anchors (at least one of `commit`, `snapshotSha256`, `revision`, or `exportId`) and explicit `coverage` (`status`, `scope`, `currentCatalog`, `historicalVersions`, `targets`, `truncated`, and optional `expectedRecords`/`expectedPackages`/`gaps`/`errors`).

The producer rejects contradictory coverage metadata:

- `status: "complete"` is rejected if `truncated: true`, `scope: "subset"`, `errors` or `gaps` are non-empty, or `expectedRecords`/`expectedPackages` disagrees with ingested counts.
- `status: "blocked"` is rejected if records were supplied or if neither `errors` nor `gaps` explains the block.
- Any record whose `(provider, registry)` disagrees with its declared source is rejected.
- Overall `coverage.status` is `"complete"` **only** when every declared source is `"complete"` with no truncation, gaps, or errors; any mix including `partial`, `blocked`, or `sample` is reported as `"partial"`, and all-blocked snapshots are reported as `"blocked"`.

### Determinism, Bounded Reads, Safety, and Immutable Publication

- **Reproducibility**: No implicit timestamps, working directories, host absolute paths, or random IDs appear in `catalog.json` or shards. Sources are sorted by `id`; records are sorted strictly by `(provider, registry, name, version, canonical(revision), canonical(variant), id)`. Gzip shards use deterministic RFC 1952 headers (`MTIME=0`, no filename, fixed OS byte `0x03`, `zlib` level 9). `snapshotId` is `sha256(canonical_json(manifest without snapshotId))`.
- **Bounded file-descriptor reads**: Manifest size (default 32 MiB), input file size (128 MiB), record size (1 MiB), shard compressed/uncompressed sizes (64 MiB), shard count (4,096), records per shard (20,000), and total records (5,000,000) are enforced on both build and read (including bounded gzip decompression). File reads open an OS descriptor (`O_RDONLY | O_NOFOLLOW` where available, `O_BINARY` on Windows), verify regular file type and `(st_dev, st_ino)` identity, read at most `max_bytes + 1` bytes in bounded chunks so a growing file cannot allocate unbounded memory, and verify before/after `fstat` and `lstat` type, identity, size, and `mtime_ns` stability.
- **Path & link safety**: Relative POSIX paths are strictly validated; `..`, absolute paths, backslashes, control characters, Windows reserved device names, symlinks, and Windows reparse points/junctions are refused.
- **Immutable snapshot publication, concurrent visibility, and interruption boundaries**:
  - Builds stage all shards and `catalog.json` into a private sibling directory (`<parent>/.<name>.staging-<pid>-<nonce>`), `fsync` each written file, and run full `validate_snapshot()` on the staged tree before publishing.
  - **New target directory**: published with a single `os.rename(staging_dir, output_dir)` on the same filesystem (`publication: "created"`, `changed: true`). Readers looking at `output_dir` never observe half-written shards or manifests.
  - **Existing identical verified snapshot**: if `output_dir` already exists (or a concurrent publisher wins the rename race) and passes full `validate_snapshot()` with the exact same `snapshotId` and `manifestSha256`, the producer removes only its own staging directory, leaves `output_dir` untouched, and returns idempotent success (`publication: "existing-identical"`, `changed: false`).
  - **Existing different snapshot or arbitrary directory**: if `output_dir` already exists and is a different snapshot, a corrupted snapshot, an empty directory, or any arbitrary non-snapshot directory, the producer preserves `output_dir` completely untouched and rejects with `error.code == "immutable"`. It never moves away, deletes, or overwrites an existing target directory, so there is **never** a missing-path window for an active snapshot and no crash can strand an older version.
  - **Updates**: publish each new catalog revision to a new output directory (e.g., keyed by revision or snapshot identity). Selecting the active revision via a separate head pointer/index reference is intentionally decoupled.
  - **Interruption & platform durability limits**:
    - Interruption before `os.rename` leaves `output_dir` absent (for a new target) or completely untouched (for an existing target); an unreferenced `.staging-*` sibling directory may remain until cleaned up, while active snapshot paths remain intact.
    - Interruption after `os.rename` leaves a complete, already-validated snapshot at `output_dir`.
    - On POSIX, the producer performs a best-effort `fsync` on `output_dir.parent` after rename; Windows does not expose portable `fsync` on directory file descriptors, so crash durability of the parent directory entry across sudden power loss relies on the host NTFS journal/filesystem semantics.
    - On POSIX, `rename(dir, empty_dir)` can replace an empty target if an unrelated process creates an empty directory between the pre-check and `os.rename`; do not point `--out` at a shared mutable scratch path owned by unrelated processes.

## Maintainer Commands

Requires Python 3 with `jsonschema` (Draft 2020-12). Schema validation is mandatory and is never silently skipped.

Publication supports Windows and Linux. Windows directory rename refuses an
existing target; Linux uses `renameat2(RENAME_NOREPLACE)` through Python's standard
`ctypes` module. This also preserves an empty directory created by another writer
immediately before publication. If the platform, C library or filesystem lacks
exclusive rename, publication fails with the old target preserved. No additional
user application dependency is introduced. Parent-directory `fsync` is best effort;
the tool does not promise recovery from storage hardware failure or lost writes.

```sh
# Build and publish an immutable snapshot directory (compression: none or gzip)
# Publish updates to a new output directory; existing identical snapshots succeed idempotently.
python tools/upstream_catalog.py build --ingest path/to/ingest.json --out path/to/snapshot-v1 --compression gzip

# Cryptographically and structurally validate an existing snapshot
python tools/upstream_catalog.py validate --snapshot path/to/snapshot

# Inspect manifest summary, source coverage, and shard inventory as JSON
python tools/upstream_catalog.py inspect --snapshot path/to/snapshot

# Run offline verified JSON queries
python tools/upstream_catalog.py query --snapshot path/to/snapshot --name fmt
python tools/upstream_catalog.py query --snapshot path/to/snapshot --provider conda-forge --target win-64
python tools/upstream_catalog.py query --snapshot path/to/snapshot --provider winget --capability metadata-only
python tools/upstream_catalog.py query --snapshot path/to/snapshot --query spdlog --exclude-yanked --limit 25
```

All commands print structured JSON to stdout and exit `0` on success or `1` with `cx-upstream-catalog-error/1` (`error.code`, `error.message`) on failure.

## Tests

```sh
python tests/upstream_catalog.py --tmp build/tests/upstream-catalog --out build/tests/upstream-catalog-report.json
```

The test suite exercises real-shaped normalized `cx-package/1` records across `cx-index`, `cx`, `vcpkg`, `bcr`, `xmake`, `conan`, `homebrew` (source + header bottle + custom `tap`), `conda-forge` (multi-subdir + collapsed `noarch`), `winget` (x64/arm64 binary + MSI metadata-only), `scoop`, and blocked `choco`, verifying standalone schemas, deterministic rebuilds, retained semantics/revisions/conditions/unknown metadata, identical vs. conflicting duplicates, coverage truthfulness, malformed/truncated input rejection, bounded file-descriptor reads (including oversized actual reads despite stale small initial `lstat`/`fstat` sizes, mid-read mutation, descriptor swap, and non-regular FD rejection), bounds/traversal/link refusal, shard/manifest/record corruption detection, immutable snapshot publication (idempotent identical re-publish, preservation and rejection of different snapshots and arbitrary/empty/corrupt directories, concurrent winner races, and rename failure cleanup), and offline JSON queries.

## Limitations and Remaining Integration Work

1. **Full-directory collectors (`01.19`)**: Upstream enumeration across all ten built-in providers (Git history/baseline walks, Homebrew Formula API, full Conda `repodata.json` per subdir, WinGet manifest trees, Scoop buckets, approved Chocolatey bulk feeds) remains separate work that will feed `cx-upstream-ingest/1` batches into this producer.
2. **Incremental updates & lifecycle (`01.21`)**: Checkpoint/resume, rate-limit/retry orchestration, withdrawal/deletion diffs between consecutive snapshots, and automated release pipelines remain to be built on top of this snapshot producer.
3. **C++ client sync & query (`01.20`, `01.22`)**: Reading `cx-upstream-catalog/1` natively inside `cx` (on-demand shard fetch, local offline mirror sync, unified `cx pkg search`/`cx pkg info`/resolution views alongside native `cx-index/1`) will be implemented in C++ without any Python runtime dependency.
4. **Live multi-upstream verification (`01.23`)**: End-to-end count/sampling reconciliation against live upstream snapshots and legacy lock compatibility tests follow once `01.19` collectors and C++ client integration are connected.
