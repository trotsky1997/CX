# Homebrew and Linuxbrew tap metadata collector

[`tools/homebrew_catalog.py`](../tools/homebrew_catalog.py) collects current Homebrew and Linuxbrew tap metadata from one pinned local Git commit for the [`cx-upstream-ingest/1` producer](upstream-catalog.md). It is a maintainer-side metadata tool: it reads Git commit trees and blobs directly, never checks out files, never performs network acquisition, and never executes Ruby, `brew`, installers, or build recipes.

## CLI and Python API

The caller supplies a local Git repository path, an immutable 40-character lowercase hex commit ID, a credential-free logical HTTPS repository URL, and a new output directory. Lazy object fetching, `git replace` refs, and interactive prompts are disabled.

```sh
python -I tools/homebrew_catalog.py \
  --repo /absolute/local/homebrew-core \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --url https://github.com/Homebrew/homebrew-core \
  --registry homebrew \
  --source-label homebrew \
  --out /absolute/new/homebrew-collection \
  --require-complete-current

python -I tools/homebrew_catalog.py \
  --repo /absolute/local/linuxbrew-core \
  --revision FULL_40_CHARACTER_COMMIT_ID \
  --url https://github.com/Homebrew/linuxbrew-core \
  --registry linuxbrew \
  --source-label linuxbrew \
  --platform-label linux \
  --include-casks \
  --out /absolute/new/linuxbrew-collection

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/homebrew-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

Available CLI options:

- `--repo`, `--revision`, `--url`, `--out`: required local repo, 40-hex commit ID, logical credential-free HTTPS URL, and target output directory.
- `--registry`: logical CX registry name (default `homebrew`; e.g. `homebrew`, `linuxbrew`, or a custom tap name).
- `--source-label`: requested provenance source label (defaults to `linuxbrew` when `--registry linuxbrew`, otherwise `homebrew`).
- `--platform-label`: optional requested platform label retained in provenance and `homebrew.target` without evaluating bottle ABI compatibility.
- `--include-casks`: also enumerate `Casks/**/*.rb` (including flat `Casks/*.rb`) alongside `Formula/**/*.rb`, with distinct `kind="cask"` and identity variation.
- `--git`: Git executable path (default `git`).
- `--require-complete-current`: fail unless every discovered recipe blob produces a valid `cx-package/1` record without current-scope failures.
- `--max-tree-bytes`, `--max-blob-bytes`, `--max-total-blob-bytes`, `--max-output-bytes`, `--max-record-bytes`, `--max-entries`, `--max-packages`: bounded resource caps that may only be lowered below their defaults.

Python API:

```python
collect(
    repo,
    revision,
    output,
    *,
    git="git",
    url,
    registry="homebrew",
    source_label=None,
    platform_label=None,
    include_casks=False,
    bounds=None,
    require_complete_current=False,
)
```

Successful runs emit a `cx-homebrew-collect-result/1` JSON object on stdout; handled failures exit nonzero with `cx-homebrew-collect-error/1` JSON (argparse syntax errors use stderr and exit code `2`).

## Enumeration, provenance, and partial semantic coverage

The collector enumerates every regular blob matching `Formula/**/*.rb` (including flat `Formula/*.rb`) and, when `--include-casks` is set, `Casks/**/*.rb` (including flat `Casks/*.rb`) in deterministic order. Each directory package identity (the `.rb` filename stem) and complete UTF-8 recipe text (`homebrew.rawRecipe`) are preserved along with the Git commit, source-relative path, and blob SHA-1/SHA-256/byte size (`homebrew.metadata`).

Static lexical scanning extracts only reliable literal observations without running Ruby:

- **Versions**: extracted only from unconditional literal `version "..."` / `'...'` declarations (`homebrew.literalVersions`). Versions are **never inferred from arbitrary URLs**; when no literal version is declared (or only dynamic/conditional expressions exist), `version` is recorded as `"unknown"` and `homebrew.versionInferredFromUrl` is `false`.
- **URLs and SHA-256 digests**: unconditional literal archive `url` and 64-hex `sha256` strings are recorded in `homebrew.literalUrls` and `homebrew.literalSha256s`; `head`, `resource`, `patch`, and conditional declarations are kept separate in `homebrew.scopedObservations`. Literal `bottle do` digests are stored per bottle tag in `homebrew.bottle.tags` with `abiEvaluated: false`.
- **Dynamic expressions and conditions**: interpolated strings (`#{...}`), computed expressions, heredocs, unknown DSL calls, and block/trailing platform conditions (`on_macos`, `on_linux`, `on_arm`, `on_intel`, `on_system`, `if`, `unless`, `case`) are retained raw in `homebrew.dynamicExpressions` and `homebrew.platformConditions`. Opaque bodies (`def ...`, `test do`, `caveats`, `post_install`, `zap`, etc.) are never parsed as formula declarations.
- **Dependencies**: raw `depends_on` and `uses_from_macos` statements are retained in `homebrew.dependencyObservations`; clear literal entries are normalized into `dependencies` with explicit `role`, raw `condition`, and `dependenciesResolved: false`, while dynamic dependency expressions remain uninterpreted with `homebrew.dependencySemanticCoverage: "partial"`.
- **Homebrew vs Linuxbrew and Formula vs Cask**: requested `sourceLabel` and optional `platformLabel` are preserved in `provenance`, `homebrew`, and `ingest.json` `snapshot`. `homebrew.bottleAbiEquivalent` and `homebrew.bottleAbiEvaluated` remain `false` so Homebrew (macOS) and Linuxbrew (Linux) bottle ABIs are never treated as identical. Formulas (`kind="formula"`) and casks (`kind="cask"`) carry distinct `homebrew.kind` and `homebrew.variation` values so upstream catalog identity keys do not collide.
- **Coverage truthfulness**: every record has `source: null` (capability `metadata-only`). Full current tap recipe enumeration (`coverage.currentCatalog`) explicitly remains distinct from historical versions (`coverage.historicalVersions: false`, empty `history.jsonl`), target/platform material completeness (`coverage.targets: []`), and consumer readiness.

## Output files, bounds, and atomic publication

Each output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | Canonical `cx-package/1` records in deterministic order. |
| `history.jsonl` | Empty (`0` bytes); historical tap commits are not traversed. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest with explicit snapshot and coverage gaps. |
| `collection.json` | `cx-homebrew-collection/1` report with pinned commit/tree, bounds, detailed counts, failures, input blob inventory, and `collectionId`. |

Default upper caps match the sibling collectors (`32 MiB` tree listing, `4 MiB` per blob, `128 MiB` total read blobs, `1 MiB` per normalized shard record, `128 MiB` total output, `200,000` tree entries, `20,000` recipe entries) and can only be lowered. Files are written and fsynced in a private sibling staging directory and published via exclusive rename; an identical existing output is idempotent, while any differing or damaged existing directory is preserved and rejected.

## Implementation state

This source and documentation implementation was authored for roadmap 01.19 and is **untested**: no collector execution, Git operation, producer build, hash/digest verification, compilation, or test suite was run.
