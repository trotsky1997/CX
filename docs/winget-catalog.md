# WinGet current-directory manifests collector

[`tools/winget_catalog.py`](../tools/winget_catalog.py) collects WinGet manifest
metadata from one pinned local `winget-pkgs` Git commit for the existing
[`cx-upstream-ingest/1` producer](upstream-catalog.md). It is a maintainer-side
tool, not a runtime dependency for ordinary CX application users.

## Command and Python API

```sh
python -I tools/winget_catalog.py \
  --repo /absolute/local/winget-pkgs \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --url https://github.com/microsoft/winget-pkgs \
  --out /absolute/new/winget-collection \
  --require-complete-current

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/winget-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

- `--revision` must be a full lowercase 40-character Git commit ID.
- `--url` defaults to `https://github.com/microsoft/winget-pkgs` and must be a
  credential-free HTTPS repository identity recorded as declared provenance.
- `--git` selects the native `git` executable (useful on Windows).
- `--registry` defaults to `winget` (`sourceIds` becomes `winget-current` or
  `winget-<registry>-current`).
- `--require-complete-current` fails if any entry under `manifests/` or any
  discovered `<version>` directory fails validation.
- `--max-*` options can lower (never raise) the built-in bounds.
- Python API:
  `collect(repo, revision, output, *, git="git", url="https://github.com/microsoft/winget-pkgs", registry="winget", bounds=None, require_complete_current=False)`.

Maintainer dependencies for running this collector: Python 3, `jsonschema`
(Draft 2020-12, required by [`tools/upstream_catalog.py`](upstream-catalog.md)),
`PyYAML` (`yaml`), and `git`. Missing `PyYAML` or `jsonschema` fails explicitly
and is never silently skipped.

Git is invoked read-only for commit/tree/blob reads under `manifests/` with
`GIT_NO_LAZY_FETCH=1`, `GIT_NO_REPLACE_OBJECTS=1`, `GIT_TERMINAL_PROMPT=0`,
`GIT_OPTIONAL_LOCKS=0`, and `GIT_ALLOW_PROTOCOL=""`. No working-tree checkout,
network fetch, installer download, or installer execution occurs.

## Manifest layout, raw retention, and coverage distinctions

The collector enumerates every manifest directory matching
`manifests/<letter>/<publisher>/<package>/<version>/*.yaml` in the pinned commit,
including multi-segment package directories whose path segments join with `.`
to form `PackageIdentifier`. Unexpected entries, non-regular Git objects,
nested subdirectories under a version directory, invalid UTF-8, NUL bytes,
duplicate YAML keys, non-finite YAML numbers, or manifest/directory coordinate
mismatches are reported explicitly in `failures` and never silently skipped.

Each `<version>` directory is validated as either:

- **Singleton** (`<PackageIdentifier>.yaml` with `ManifestType: singleton` or
  legacy `Installers` without `ManifestType`), or
- **Multi-file** (`<PackageIdentifier>.yaml` with `ManifestType: version`,
  `<PackageIdentifier>.installer.yaml` with `ManifestType: installer`,
  `<PackageIdentifier>.locale.<DefaultLocale>.yaml` with
  `ManifestType: defaultLocale`, and zero or more unique
  `<PackageIdentifier>.locale.<Locale>.yaml` files with `ManifestType: locale`).

Every accepted `cx-package/1` record:

- Preserves original `manifests/<letter>/<publisher>/<package>/<version>`
  coordinates, blob identities (`gitBlob`, `sha256`, `bytes`), complete raw
  YAML text (`rawYaml`), and parsed YAML objects under `winget.manifests`.
- Retains all `Installers` entries, installer defaults, `Architecture`, `Scope`,
  `InstallerType`, `NestedInstallerType`, and `Dependencies` as uninterpreted
  metadata (`targetsEvaluated: false`, `dependenciesEvaluated: false`,
  `dependenciesResolved: false`). No target architecture or installer is
  selected (`winget.selectedArchitecture` is omitted).
- Lists current-commit enumerated versions in `releases` (tagged with
  `sourceScope: "current-commit-directory"`), while explicitly distinguishing
  historic repository commits: withdrawn or deleted versions from historic
  commits are **not** collected (`historicalVersions: false`,
  `withdrawnHistoricCommitsCollected: 0`, and `history.jsonl` is empty).
- Sets `source: null` so every record is classified as **metadata-only**
  (`recipeExecution: "not-run"`). Executable installers and setup scripts are
  never equated with portable consumer material (`consumerMaterial: false` on
  every installer entry).

## Output files, bounds, and atomic publication

Successful collections write an immutable output directory containing:

| File | Contents |
| --- | --- |
| `records.jsonl` | Deterministically sorted `cx-package/1` metadata-only records, one per accepted `(package, version)` directory. |
| `history.jsonl` | Empty; withdrawn/deleted historic commits are not collected. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest for `tools/upstream_catalog.py`. |
| `collection.json` | `cx-winget-collection/1` report with pinned commit, bounds, coverage, explicit counts (`packageDirectories`, `versionDirectories`, `records`, `packages`, manifest role counts, `installerEntries`, `failures`, `readBlobBytes`), failures, input blob inventory, file inventory, and `collectionId`. |

Default upper caps (which CLI/API bounds can only lower):

| Bound | Default cap |
| --- | ---: |
| `maxTreeBytes` | 128 MiB |
| `maxBlobBytes` | 4 MiB |
| `maxTotalBlobBytes` | 512 MiB |
| `maxOutputBytes` | 512 MiB |
| `maxRecordBytes` | 1 MiB |
| `maxEntries` | 1,500,000 |
| `maxPackages` | 100,000 |
| `maxVersions` | 500,000 |
| `maxYamlFilesPerVersion` | 64 |
| `maxYamlNesting` | 64 levels |
| `maxYamlNodes` | 100,000 |

Files are written and synced into a private sibling staging directory and
published via one exclusive rename (`catalog._rename_snapshot_exclusive`).
Existing byte-identical collections succeed idempotently (`changed: false`);
any differing, damaged, or arbitrary existing target is preserved untouched and
rejected with `error.code == "immutable"`.

## Implementation state

This source and documentation were written for roadmap 01.19 and have **not**
been executed, compiled, or tested. No collector run, Git command, PyYAML/JSON
schema execution, producer build, digest calculation, or validation check was
performed during this task, and no actual snapshot counts or coverage results
are claimed.
