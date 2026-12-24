# Bazel Central Registry metadata collector

[`tools/bcr_catalog.py`](../tools/bcr_catalog.py) implements a maintainer-side metadata collector for one pinned local Bazel Central Registry (BCR) Git snapshot, emitting [`cx-upstream-ingest/1`](upstream-catalog.md) batches for [`tools/upstream_catalog.py`](../tools/upstream_catalog.py). It is a maintainer tool, not a runtime Python dependency for CX users, and does not fetch external archives or execute Starlark, Bazel, extensions, patches, or `presubmit.yml` recipes.

## Run against a pinned local Git snapshot

The caller supplies `--repo`, a complete 40-character lowercase commit ID (`--revision`), an explicit credential-free HTTPS repository identity (`--url`), and `--out`. Metadata is read exclusively from that commit's Git trees and blobs with `GIT_NO_LAZY_FETCH=1`, `GIT_NO_REPLACE_OBJECTS=1`, `GIT_TERMINAL_PROMPT=0`, and `GIT_ALLOW_PROTOCOL=""`. Working tree edits and `git replace` references do not affect the view.

```sh
python -I tools/bcr_catalog.py \
  --repo /absolute/local/bazel-central-registry \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --url https://github.com/bazelbuild/bazel-central-registry \
  --out /absolute/new/bcr-collection \
  --require-complete

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/bcr-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

CLI options follow the existing vcpkg/xmake collector style: `--registry` (default `bcr`), `--git` (default `git`), `--require-complete`, and lowering-only `--max-*` bounds (`--max-tree-bytes`, `--max-blob-bytes`, `--max-total-blob-bytes`, `--max-output-bytes`, `--max-record-bytes`, `--max-entries`, `--max-modules`, `--max-versions`). The Python entry point is `collect(repo, revision, output, *, git="git", url, registry="bcr", bounds=None, require_complete=False)`.

Success prints a `cx-bcr-collect-result/1` JSON object to stdout; handled argument, Git, integrity, schema, coverage, budget, or immutability errors exit `1` with a `cx-bcr-collect-error/1` JSON object.

## Collected files and normalized metadata

The immutable output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | Canonical `cx-package/1` records sorted by `(name, version)`, one per collected module version. |
| `modules.jsonl` | Per-module summaries sorted by `name`, including declared versions, present/missing/unlisted version directories, `yanked_versions`, and `latestActiveVersion`. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest pointing to `records.jsonl` with explicit snapshot and coverage metadata. |
| `collection.json` | Optional `bazel_registry.json` metadata, bounds, coverage, explicit counts, failures, sorted input blob records (`path`, `gitBlob`, `sha256`, `bytes`), file inventory, and deterministic `collectionId`. |

Collected per-module and per-version metadata:

- **Registry and module inventory**: Reads optional `bazel_registry.json`, enumerates `modules/<name>/metadata.json`, and extracts `versions`, `yanked_versions` (preserved with `yanked: true`, `bcr.yankedReason`, and `releases[].reason`), `homepage`, `maintainers`, and `repository` fields.
- **Source provenance (`source.json`)**: Preserves `type` (`archive`, `git_repository`, `local_path`, or other), `url`/`urls`/`mirror_urls`, `strip_prefix`, `integrity`, `archive_type`, `docs_url`, `remote_patches` (`remote_patch_strip`), ordered `patches` (`patch_strip`), ordered `overlay` maps, and raw `source.json` as uninterpreted provenance. Checks whether declared `patches/` and `overlay/` files exist as regular blobs in the pinned Git tree without fetching or verifying external archives.
- **Module declaration (`MODULE.bazel`)**: Parses `MODULE.bazel` with Python's `ast` module without executing Starlark. Preserves the complete raw text in `bcr.module.text`, `module(...)` metadata (`compatibility_level`, `repo_name`, `bazel_compatibility`), `bazel_dep(...)` edges (`name`, `role`, `version`, `devDependency`, `alias`, `maxCompatibilityLevel`), `use_extension`, `use_repo`, `use_repo_rule`, `register_toolchains`, `register_execution_platforms`, `include`, overrides, and any unrecognized constructs.
- **Auxiliary files**: Records Git blob references for `presubmit.yml` and `attestations.json` when present without executing them.

## Coverage, bounds, and publication

All emitted `cx-package/1` records set `source` to `null` and `dependenciesResolved` to `false`; [`tools/upstream_catalog.py`](../tools/upstream_catalog.py) classifies them as `metadata-only`. Package-directory and listed-version enumeration are kept distinct from target platform evaluation (`targets: []`), source verification, and consumer readiness.

Missing or invalid listed material — such as a version listed in `metadata.json` without a corresponding directory, missing `metadata.json`, missing `source.json` or `MODULE.bazel`, missing declared `patches/` or `overlay/` files, invalid SRI format, or non-HTTPS archive coordinates — is never silently skipped or hidden behind fabricated full coverage:

- Violations are recorded in `failures` and `coverage.errors`, `expectedRecords` / `expectedPackages` retain the full expected counts, `historicalVersions` (and `currentCatalog` when module metadata or `latestActiveVersion` is affected) becomes `false`, and `coverage.status` remains `partial`.
- Under `--require-complete`, any missing or failed listed material aborts collection with a `coverage` error; if no valid records can be produced, collection also fails rather than publishing an empty complete claim.

Version 1 caps default to 32 MiB tree listing, 4 MiB per blob, 128 MiB total blobs, 1 MiB per downstream shard record, 128 MiB total output, 300,000 tree entries, 20,000 modules, and 200,000 version directories (with 64-level JSON nesting and 20,000 `MODULE.bazel` statements). Publication writes durable files into a private sibling staging directory and promotes via exclusive rename (`catalog._rename_snapshot_exclusive`), returning idempotent success on a byte-identical target and rejecting any differing or damaged existing directory.

## Implementation state

This source implementation and documentation were written for roadmap 01.19 and were not executed or tested. No collector, Git operation, producer, digest, test, compilation, or validation command was run for this change, and no live snapshot counts or coverage figures are claimed.
