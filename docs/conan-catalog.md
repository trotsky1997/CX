# Conan Center Index current-directory collector

[`tools/conan_catalog.py`](../tools/conan_catalog.py) implements the full
current Conan Center Index (`recipes/`) package directory collector for the
[upstream catalog producer](upstream-catalog.md). It is a maintainer-only tool
and adds no Python or PyYAML dependency for ordinary CX users.

## Run against an immutable local Git snapshot

The caller supplies a complete 40-character Git commit ID and an explicit
credential-free HTTPS repository identity (`--url`). The collector reads Git
trees and blobs directly from that commit (`recipes/` subtree only) without
creating a checkout, reading the working tree, honoring `git replace` refs, or
making any Conan v2 server or network calls. Lazy object fetching and terminal
prompts are disabled.

```sh
python -I tools/conan_catalog.py \
  --repo /absolute/local/conan-center-index \
  --revision COMMIT_SHA_40_HEX \
  --url https://github.com/conan-io/conan-center-index \
  --out /absolute/new/conan-collection \
  --require-complete-current

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/conan-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py validate --snapshot /absolute/new/catalog-snapshot
python -I tools/upstream_catalog.py query --snapshot /absolute/new/catalog-snapshot \
  --provider conan --capability metadata-only
```

### Maintainer dependencies

`tools/conan_catalog.py` requires:

- Python 3
- `jsonschema` (Draft 2020-12, used via [`tools/upstream_catalog.py`](../tools/upstream_catalog.py))
- `PyYAML` (`yaml`, used with `yaml.BaseLoader` and `yaml.compose_all` so version scalars such as `"1.10"` are preserved as exact strings without implicit float/int/bool coercion, custom tags, duplicate keys, or recursive alias expansion)
- `git` (selectable via `--git ABSOLUTE_GIT_EXE`)

If `PyYAML` or `jsonschema` is unavailable, the collector fails cleanly with
structured JSON (`error.code == "dependency"`) and exit code `1` without
installing packages or skipping validation.

## Enumeration, raw retention, and explicit limitations

The collector enumerates every `recipes/<package>` directory in the pinned Git
commit, reads `recipes/<package>/config.yml`, enumerates every version declared
in `versions:`, and maps each version to its `recipes/<package>/<folder>/`
containing `conanfile.py` and (when present) `conandata.yml`.

- **No Python recipe execution**: `conanfile.py` is never imported, `eval`/`exec`-ed, or run. A bounded non-executing lexical scanner extracts static literal class attributes (`license`, `description`, `homepage`, `package_type`, `settings`, `options`, `default_options`) and literal or `conan_data`-aliased `requires`/`tool_requires`/`build_requires`/`python_requires`/`test_requires` edges while preserving complete raw `conanfile.py`, `conandata.yml`, and `config.yml` text and hashes inside `conan`.
- **Dynamic recipes remain enumerated**: Recipes with conditional `if`/`else` guards, computed requirements, `requirements`/`build_requirements`/`configure`/`config_options`/`package_id`/`validate` hooks, or unrecognized `ConanFile` class hierarchies are still enumerated across the entire `recipes/` directory, marked with `conan.dynamicMetadata: true` and `metadataWarning`, and preserved raw as partial uninterpreted metadata (`--require-complete-current` succeeds as long as directory/YAML/UTF-8/coordinate metadata is valid).
- **Metadata-only records (`source: null`)**: Every emitted `cx-package/1` record sets `source: null` (`capability.kind == "metadata-only"`, `dependenciesResolved: false`). Raw `conandata.yml` `sources[version]` and `patches[version]` blocks (including whether declared `patch_file` paths exist in the Git tree) are preserved verbatim under `conan.sources`, `conan.patches`, and `conan.versionData`.
- **Separated history, revisions, targets, and consumer readiness**:
  - `coverage.status` is always `"partial"` and `coverage.scope` is `"current"`.
  - `coverage.historicalVersions` is `false` (prior Git commits are not walked).
  - `coverage.targets` is `[]` (no Conan `settings`, `options`, `package_id`, or solver graph is evaluated).
  - `limitations` in `collection.json` explicitly declares `serverRecipeRevisionsAvailable: false` and `serverBinaryRevisionsAvailable: false` (because public `conan-center-index` Git snapshots do not expose Conan v2 server `RREV`/`PREV` revisions or prebuilt binary packages), alongside `recipePythonExecuted: false`, `solverEvaluated: false`, and `consumerReadyProven: false`.
  - `record["revision"]` remains `null` rather than fabricating a server `RREV` from Git blobs; Git tree/blob OIDs and SHA-256 digests are preserved in `conan.folderTree` and `conan.metadata`.

## Collected files

| File | Contents |
| --- | --- |
| `records.jsonl` | Deterministically sorted `cx-package/1` records (`(name, version)`), validated against `package.schema.json` and `upstream-shard-record.schema.json`. |
| `packages.jsonl` | Per-package directory summaries (`config.yml`, mapped versions, any `unreferencedFolders`, and package failures). |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest for [`tools/upstream_catalog.py`](../tools/upstream_catalog.py). |
| `collection.json` | Precise counts, `limitations`, `coverage`, `failures`, deduplicated `inputs` blob digests/sizes, file inventory, and deterministic `collectionId`. |

## Bounds and atomic publication

All Git tree listings, individual blob reads, total blob bytes, YAML node/byte
budgets, record sizes, and total collection output bytes are strictly bounded
with command-line options capable of lowering the built-in caps:

| Bound | Default Cap |
| --- | ---: |
| Git tree listing | 64 MiB |
| Individual metadata blob | 4 MiB |
| All requested metadata blobs | 256 MiB |
| Individual normalized record | 1 MiB |
| Complete collection output | 512 MiB |
| Tree entries / packages / config versions | 500,000 / 50,000 / 500,000 |
| YAML nesting / nodes / scalar / total decoded | 32 / 90,000 / 1 MiB / 12 MiB |

Files are written and `fsync`-ed into a private sibling staging directory and
published with one exclusive directory rename (`renameat2(RENAME_NOREPLACE)` on
Linux, native exclusive rename on Windows). Re-running against an identical
collection returns idempotent success (`changed: false`); any differing or
non-matching existing target is preserved untouched and rejected (`error.code == "immutable"`).

**Verification status**: Implementation and documentation were written directly without running tests, syntax checks, or collector executions in this environment.
