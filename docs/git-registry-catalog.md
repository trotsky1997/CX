# Local Git CX Registry and Workspace Metadata Collector

[`tools/git_registry_catalog.py`](../tools/git_registry_catalog.py) collects
metadata-only `cx-package/1` records from a pinned local Git commit of a
convention-following CX package workspace (`packages` layout) or native
`cx-index/1` registry (`cx-index` layout) for the
[`cx-upstream-ingest/1` producer](upstream-catalog.md). It is a maintainer-side
tool and introduces no runtime Python dependency for CX application users.

## Command and Python API

The caller must supply a full 40-character lowercase commit ID (`--revision`),
an explicit credential-free HTTPS logical repository identity (`--url`), and an
explicit `--layout` (`packages` or `cx-index`) so layout detection never guesses.
Git is invoked read-only against the local repository with `GIT_NO_LAZY_FETCH=1`,
`GIT_NO_REPLACE_OBJECTS=1`, `GIT_TERMINAL_PROMPT=0`, `GIT_OPTIONAL_LOCKS=0`,
and `GIT_ALLOW_PROTOCOL=""`. No working-tree checkout, build script, generator,
native build target, or network acquisition runs.

```sh
python -I tools/git_registry_catalog.py \
  --repo /absolute/local/cx-registry \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --layout packages \
  --prefix packages \
  --url https://example.org/acme/cx-packages \
  --out /absolute/new/packages-collection \
  --require-complete-current

python -I tools/git_registry_catalog.py \
  --repo /absolute/local/cx-index-repo \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --layout cx-index \
  --prefix . \
  --url https://example.org/acme/cx-registry \
  --out /absolute/new/cx-index-collection \
  --require-complete-current

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/cx-index-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

CLI options:

- `--repo PATH` (required): local Git repository path.
- `--revision OID` (required): full 40-character lowercase commit ID.
- `--layout packages|cx-index` (required): explicit repository layout.
- `--prefix PATH` (default `.`): relative POSIX directory prefix inside the commit (max 128 characters).
- `--url HTTPS_URL` (required): credential-free HTTPS logical repository identity.
- `--out PATH` (required): new or identical immutable output directory.
- `--registry NAME` (optional): logical registry name (`cx` default for `packages`, `cx-index` default for `cx-index`).
- `--git PATH` (default `git`): native Git executable path.
- `--require-complete-current`: fail unless all discovered package manifests (`packages`) or release entries (`cx-index`) succeed with zero current-scope failures.
- `--max-tree-bytes`, `--max-blob-bytes`, `--max-total-blob-bytes`, `--max-output-bytes`, `--max-record-bytes`, `--max-entries`, `--max-packages`, `--max-releases`: integer caps that may be lowered from defaults, never raised.

Python API:

```python
collect(
    repo,
    revision,
    output,
    *,
    layout,
    url,
    prefix=".",
    registry=None,
    git="git",
    bounds=None,
    require_complete_current=False,
)
```

Dependencies: Python 3.11+ standard library `tomllib` (for `cx.toml` and
`cx-registry.toml` parsing without executing build files or generators), `git`
CLI, and [`tools/upstream_catalog.py`](../tools/upstream_catalog.py) with its
existing `jsonschema` Draft 2020-12 schema dependency.

## Layout Semantics and Metadata-Only Guarantees

### `packages` layout (`provider = "cx"`)

- Enumerates every `cx.toml` entry under `--prefix` in deterministic path order.
- Parses manifests strictly with `tomllib` (UTF-8, no NUL bytes, non-finite floats rejected, nesting depth capped at 64); never executes generators, `[native]`, `[programs]`, or build steps.
- Excludes workspace-only manifests (`[workspace]` without `[package]`), recording them in `workspaces.jsonl` and `collection.json` (`counts.workspaceManifests`, `workspaces[]`) rather than emitting package records. Manifests declaring both or neither `[package]`/`[workspace]` are reported as metadata failures.
- Rejects duplicate `(name, version)` conflicts across `cx.toml` manifests with `error.code == "conflict"`.
- Preserves package names, explicit or defaulted (`0.1.0`) versions, `exports`, dependency declarations across `dependencies`, `private-dependencies`, `build-dependencies`, `dev-dependencies`, and uninterpreted `target.*` / `feature.*` overlays (`active: false`), raw UTF-8 manifest text (`cx.rawManifest`), parsed TOML (`cx.manifest`), package directory/tree coordinates (`provenance`, `sourceProvenance`, `revision`), and sibling `cx.*.toml` fragment filenames.
- Sets top-level `source` to `null` so all emitted records remain `metadata-only` (`dependenciesResolved: false`, `cx.targetsEvaluated: false`, `cx.historyCollected: false`, `cx.buildReadinessEvaluated: false`).

### `cx-index` layout (`provider = "cx-index"`)

- Reads `<prefix>/index.json` (`cx-index/1`) and optional `<prefix>/cx-registry.toml` (`cx-registry/1`) from the pinned commit.
- Retains every release record across `packages.<name>.versions[]` (including yanked releases and `withdrawalReason`), preserving `owner`, `exports`, dependency declarations, `metadataTarget`, `cpp`, `bindings`, original `source` coordinates (`cxIndex.nativeSource`, `sourceProvenance`), and full raw release objects (`cxIndex.rawRelease`), plus verbatim `raw-index.json` and `cx-registry.toml` (when present) in the collection output.
- Sets top-level `source` to `null` and marks every imported release `metadata-only` (`cxIndex.importedMetadataOnly: true`, `cxIndex.autoConsumed: false`) without fetching, verifying, or auto-consuming historical native archives, source snapshots, or binaries.

### Coverage Separation

Full current tree/release enumeration is explicitly distinguished from Git
history, platform resolution, and build readiness. Even when
`coverage.currentCatalog` is `true`, `coverage.status` remains `"partial"`,
`coverage.historicalVersions` is `false`, `coverage.targets` is `[]`, and
`coverage.truncated` is `false`.

## Outputs, Bounds, and Atomic Publication

Output directory files:

| File | Contents |
| --- | --- |
| `records.jsonl` | Deterministically sorted `cx-package/1` records validated against `package.schema.json` and `upstream-shard-record.schema.json`. |
| `history.jsonl` | Empty (`0` bytes); Git history is not traversed. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest for `tools/upstream_catalog.py`. |
| `collection.json` | Pinned commit, root tree, layout, bounds, coverage, counts, failures, input blob identities/SHA-256/byte sizes, output file inventory, and `collectionId`. |
| `workspaces.jsonl` | (`packages` layout) Excluded workspace-only `cx.toml` manifests and raw text. |
| `raw-index.json` | (`cx-index` layout) Verbatim `index.json` bytes from the pinned commit. |
| `cx-registry.toml` | (`cx-index` layout, when present) Verbatim `cx-registry.toml` bytes from the pinned commit. |

Default bounds (can only be lowered): `maxTreeBytes` 32 MiB, `maxBlobBytes`
4 MiB, `maxTotalBlobBytes` 128 MiB, `maxOutputBytes` 128 MiB, `maxRecordBytes`
1 MiB, `maxEntries` 200,000, `maxPackages` 20,000, `maxReleases` 500,000, and
64 levels of JSON/TOML nesting. Publication stages files into a sibling temporary
directory using `upstream_catalog._write_file_durable`, promotes exclusively via
`upstream_catalog._rename_snapshot_exclusive`, preserves/verifies identical
existing directories idempotently, and refuses different or damaged targets.

## Implementation Status

This source and documentation change was written for roadmap 01.19 and is
**untested**. No Python execution, test suite, compilation, static check,
collector run, producer run, Git command, or digest verification was executed.
