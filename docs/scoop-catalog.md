# Scoop current-bucket collector

[`tools/scoop_catalog.py`](../tools/scoop_catalog.py) implements the Scoop bucket
collector for the [upstream catalog producer](upstream-catalog.md). It is a
maintainer tool that reads current `bucket/*.json` manifests from an immutable
local Git commit without adding runtime Python requirements for CX application
users.

## Run against an immutable local Git snapshot

The caller supplies a complete 40-character commit ID (`--revision`) and an
explicit credential-free HTTPS repository identity (`--url`). The URL is
recorded as declared provenance; the collector does not inspect remote configs,
check out the repository, or perform network requests. Metadata is read directly
from the commit's Git trees and blobs with `git replace` references, lazy
fetches, and terminal prompts disabled.

```sh
python -I tools/scoop_catalog.py \
  --repo /absolute/local/scoop-bucket \
  --revision COMMIT_SHA_40_HEX \
  --url https://github.com/ScoopInstaller/Main \
  --out /absolute/new/collection

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/collection/ingest.json \
  --out /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py validate --snapshot /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py query --snapshot /absolute/new/catalog-snapshot \
  --provider scoop --capability metadata-only
```

On Windows, `--git ABSOLUTE_GIT_EXE` selects the native Git executable. Python
with the existing `jsonschema` dependency (used by `tools/upstream_catalog.py`)
and `git` are required only for this maintainer workflow.

## Strict parsing and failure semantics

All direct `bucket/*.json` manifests at the pinned commit are enumerated and
parsed strictly in deterministic order:

- Invalid UTF-8, UTF-8 BOMs, NUL bytes, non-JSON syntax, duplicate object keys,
  non-finite numbers, nesting deeper than 64 levels, and non-object roots fail
  collection.
- Non-lowercase `.json` suffixes, case-insensitive duplicate manifest stems,
  Windows-reserved app stems, nested JSON files under subdirectories of
  `bucket/`, and non-regular Git objects (such as symlinks or submodules) fail
  collection.
- Malformed known fields (`version`, `url`, `hash`, `extract_dir`, `extract_to`,
  `depends`, `suggest`, `architecture`, `installer`, `uninstaller`, `innosetup`,
  `msi`, `pre_install`, `post_install`, `pre_uninstall`, `post_uninstall`,
  `description`, `homepage`, `license`, `##`) are rejected.
- Any collection or validation error aborts before creating `--out`, returning a
  nonzero exit code and a `cx-scoop-collect-error/1` JSON object on stdout
  without publishing partial results.

## Collected files and normalized conventions

On success, the immutable output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | Canonical `cx-package/1` records, one line per manifest in deterministic order. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest referencing `records.jsonl` with explicit coverage and gaps. |
| `collection.json` | Counts, non-JSON/subdirectory inventory, `history` non-collection declaration, input blob SHA-256/size observations, file inventory, and deterministic `collectionId`. |

Normalized `cx-package/1` conventions:

- **Metadata-only capability**: `source` is always `null` and
  `dependenciesResolved` is `false`. No PowerShell hook, installer, uninstaller,
  or download URL is executed, verified, or fetched.
- **Full raw retention**: The complete parsed JSON manifest is preserved in
  `scoop.manifest`, preserving unsupported or unevaluated declarations
  (`bin`, `psmodule`, `shortcuts`, `persist`, `env_add_path`, `env_set`,
  `checkver`, `autoupdate`, `notes`, `##`, etc.). Detected uninterpreted
  features are summarized in `scoop.uninterpretedFeatures`.
- **Architectures and URLs**: Root and per-architecture artifacts (`url`,
  `hash`, `extract_dir`, `extract_to`) are retained in `scoop.artifacts` and
  `scoop.architectures` without selecting a target architecture (`targets` stays
  `[]`).
- **Scripts and installers**: `pre_install`, `post_install`, `pre_uninstall`,
  and `post_uninstall` bodies are preserved in `scoop.scripts` (`scriptsExecuted:
  false`); `installer`, `uninstaller`, `innosetup`, and `msi` declarations are
  preserved in `scoop.installers` (`executesInstaller: false`).
- **Dependencies**: Root and architecture-scoped `depends` entries are emitted
  with `role: "runtime"`, preserving `declaration`, optional cross-bucket
  `bucket`, and `condition: "architecture=<arch>"`. `suggest` stays in
  `scoop.suggest`.
- **Explicit non-historical coverage**: `coverage.status` is `"partial"`,
  `coverage.scope` is `"current"`, `coverage.currentCatalog` is `true` when
  complete, `coverage.historicalVersions` is `false`, `releases` contains only
  the pinned commit's current version, and `collection.json` records
  `history: {"collected": false, "status": "not-collected", ...}`.

## Bounds and atomic publication

Default upper bounds can be lowered (not raised) via CLI flags:

| Bound | Cap |
| --- | ---: |
| Git tree listing (`--max-tree-bytes`) | 32 MiB |
| Individual manifest blob (`--max-blob-bytes`) | 4 MiB |
| Total requested blob bytes (`--max-total-blob-bytes`) | 128 MiB |
| Individual normalized record (`--max-record-bytes`) | 1 MiB |
| Complete collection output (`--max-output-bytes`) | 128 MiB |
| Tree entries / manifests (`--max-entries` / `--max-manifests`) | 200,000 / 50,000 |

Files are written and synced inside a private sibling staging directory and
published via a single exclusive rename using `upstream_catalog.py`'s staging
helpers. Existing byte-identical collections return `changed: false`
idempotently; differing or non-matching targets are preserved and rejected.
