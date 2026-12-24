# Conda / conda-forge local repodata collector

[`tools/conda_catalog.py`](../tools/conda_catalog.py) implements the maintainer-side
metadata-only Conda / conda-forge repodata collector for the
[upstream catalog producer](upstream-catalog.md) (`cx-upstream-ingest/1`). It
reads only from an explicitly prepared local repodata snapshot directory and
snapshot manifest, performs no network downloads, no Git operations, no archive
payload verification, and no package script or recipe execution, and introduces no
runtime Python dependency for ordinary CX application users.

## Local snapshot manifest (`cx-conda-snapshot/1`)

The caller provides a local snapshot manifest (`--manifest`) and optionally a
snapshot root directory (`--snapshot-dir`, defaulting to the manifest's parent
directory). Every supplied subdir lists its subdir identifier, logical source
URL, optional relative `repodataPath` (defaulting to `<subdir>/repodata.json`),
and optional per-subdir `snapshotLabel` (defaulting to the manifest's
`snapshotLabel`).

```json
{
  "format": "cx-conda-snapshot/1",
  "schema": 1,
  "snapshotLabel": "conda-forge-2026-12-22",
  "channelUrl": "https://conda.anaconda.org/conda-forge",
  "provider": "conda-forge",
  "registry": "conda-forge",
  "channelCoverage": {
    "channelPlatformComplete": false,
    "expectedSubdirs": [
      "linux-64",
      "linux-aarch64",
      "osx-64",
      "osx-arm64",
      "win-64",
      "noarch"
    ]
  },
  "subdirs": [
    {
      "subdir": "linux-64",
      "repodataPath": "linux-64/repodata.json",
      "sourceUrl": "https://conda.anaconda.org/conda-forge/linux-64/repodata.json",
      "snapshotLabel": "conda-forge-2026-12-22-linux-64"
    },
    {
      "subdir": "noarch",
      "repodataPath": "noarch/repodata.json",
      "sourceUrl": "https://conda.anaconda.org/conda-forge/noarch/repodata.json"
    }
  ]
}
```

`channelUrl` and every subdir `sourceUrl` must be credential-free HTTPS URLs
without queries, fragments, or host filesystem paths. Relative `repodataPath`
values are validated against traversal, reserved names, symlinks, and Windows
reparse points.

## CLI usage

```sh
python -I tools/conda_catalog.py \
  --manifest /absolute/local/conda-snapshot/manifest.json \
  --snapshot-dir /absolute/local/conda-snapshot \
  --out /absolute/new/conda-collection

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/conda-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py validate --snapshot /absolute/new/catalog-snapshot
```

Options:

- `--manifest PATH` (required): Local `cx-conda-snapshot/1` manifest file.
- `--snapshot-dir PATH`: Local directory containing the prepared `<subdir>/repodata.json` files (defaults to `--manifest` parent).
- `--out PATH` (required): Target immutable collection directory.
- `--provider NAME`: Override the manifest `provider` (defaults to manifest value, or `conda-forge`).
- `--registry NAME`: Override the manifest `registry` (defaults to manifest value, or `conda-forge`).
- `--compression {none,gzip}`: Compression declared in `ingest.json` (default `gzip`).
- `--require-complete-channel`: Fail before publication unless explicit channel-wide platform completeness holds with zero missing platforms.
- Bound caps (may be lowered, never raised above defaults): `--max-manifest-bytes`, `--max-repodata-bytes`, `--max-total-input-bytes`, `--max-subdirs`, `--max-records`, `--max-record-bytes`, `--max-output-bytes`.

Successful runs emit one `cx-conda-collect-result/1` JSON object on stdout and
exit `0`; handled errors emit `cx-conda-collect-error/1` JSON and exit `1`.

## Repodata parsing, identities, and metadata-only records

The immutable output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | One normalized `cx-package/1` metadata-only record per archive material in deterministic canonical order. |
| `ingest.json` | A validated `cx-upstream-ingest/1` source manifest with snapshot digest, bounds, and truthful coverage for `tools/upstream_catalog.py`. |
| `collection.json` | Exact global and per-subdir counts, `channelCoverage`, input SHA-256/byte inventory, file inventory, and deterministic `collectionId`. |

For each supplied subdir, the collector parses both `packages` (`.tar.bz2`) and
`packages.conda` (`.conda`) sections from `repodata.json` and preserves:

- `name`, `version`, `build`, `build_number` (`buildNumber`), `subdir`, `depends`, `constrains`, and `timestamp` (when present)
- The original archive filename (`<name>-<version>-<build>.<ext>`), relative `archivePath`, `repodataSection`, `channel`, `sourceUrl`, `archiveUrl`, and `snapshotLabel`
- The complete uninterpreted `rawRecord` object inside `conda-forge.rawRecord`
- `removed` membership (`yanked: true` and `conda-forge.yankedInRepodata: true` if an archive key in `packages` or `packages.conda` also appears in `removed`, without silently dropping entries)

Both `.tar.bz2` and `.conda` archive formats are preserved as **distinct
materials and build identities** (`revision` and `conda-forge` both include
`subdir`, `build`, `buildNumber`, and `archiveFormat`), so `upstream_catalog.py`'s
identity hash never merges `.tar.bz2` and `.conda` builds or incompatible builds
sharing the same `(name, version)`.

All collected `cx-package/1` records set `source: null`, `dependenciesResolved: false`,
dependency edges with `active: false` (`role` mapped consistently with
[`src/conda.cpp`](../src/conda.cpp) into `target`, `runtime`, `platform`, or
`constraint`), and `recipeWarning`, so downstream `cx-upstream-catalog/1`
records remain strictly `metadata-only` (`recipeExecution: "not-run"`).

## Exact counts and coverage truthfulness

The collector separates package directory/enumeration counts from versions,
builds, materials, and consumer readiness:

| Metric | Definition |
| --- | --- |
| `packageNames` | Distinct package `name` values across processed subdirs |
| `packageVersions` | Distinct `(name, version)` pairs |
| `builds` | Distinct `(name, version, subdir, build, buildNumber)` build tuples |
| `materials` | Distinct `(name, version, subdir, build, buildNumber, archiveFormat)` archive records (`tarBz2Materials + condaMaterials`) |

Coverage truthfulness rules:

- **Supplied subdir completeness** (`suppliedSubdirsComplete`) is `true` only when every subdir listed in the manifest is processed completely with zero invalid, truncated, or skipped records.
- **Channel-wide platform completeness** (`channelPlatformComplete`) requires an explicit `channelCoverage` declaration with `channelPlatformComplete: true`, non-empty `expectedSubdirs`, and zero missing platforms.
- If `channelCoverage` is omitted, `channelPlatformComplete` is `false`, or any `expectedSubdirs` entry is absent from the supplied subdirs, `missingPlatforms` is listed explicitly and `coverage.status` is reported as `"partial"` (`scope: "subset"`).
- **Historic repodata coverage is never invented**: `coverage.historicalVersions` is always `false`, `releases` remains `[]`, and no historical channel state is synthesized.

## Bounds and atomic publication

Inputs are read via `tools/upstream_catalog.py`'s bounded regular-file descriptor
reader (`read_regular_file_bounded`) with symlink/reparse-point refusal, path
traversal checks, duplicate-key/non-finite JSON rejection, and iterative JSON
nesting depth checks (`<= 64`). Default upper bounds:

| Bound | Default Cap |
| --- | ---: |
| Manifest file | 16 MiB |
| Individual `repodata.json` | 256 MiB |
| Cumulative input bytes | 1 GiB |
| Supplied subdirs | 128 |
| Cumulative records | 2,000,000 |
| Individual normalized record | 1 MiB |
| Complete collection output | 1 GiB |

Invalid, malformed, or truncated input or exceeded bounds fail before any output
directory is created or published. Output files (`records.jsonl` in canonical
deterministic order, `ingest.json`, and `collection.json`) are durably written
into a private sibling staging directory and published via exclusive directory
rename (`_rename_snapshot_exclusive`). Existing byte-identical collections
succeed idempotently (`changed: false`); different or arbitrary existing output
directories are preserved untouched and rejected (`error.code == "immutable"`).

## Status

Implementation and documentation only; untested in this development task (no
test runner, compilation, or collector execution was performed).
