# Local Offline Unified Upstream Catalog Reader (`cx-catalog-query-result/1`)

[`tools/catalog_query.py`](../tools/catalog_query.py) provides an offline,
read-only unified query CLI and Python API over one or more explicit local
[`cx-upstream-catalog/1`](upstream-catalog.md) snapshot output directories for
ROADMAP `01.20` and `01.22`.

It uses Python 3's standard library only (no `jsonschema`, network requests, or
hash verification) and never modifies snapshots, merges same-name packages across
providers, evaluates build recipes, resolves dependency graphs, or permits
consumption of queried packages.

## Exact Supported Scope

What this tool **does**:

- Reads one or more explicit local `cx-upstream-catalog/1` output directories
  (`--catalog` / `--snapshot`), requiring explicit paths with no implicit
  directory, environment, or network discovery.
- Exposes four subcommands: `search`, `show`, `versions`, and `dependencies`.
- Emits deterministic JSON (`cx-catalog-query-result/1`) containing source
  snapshot identity (`snapshotId`, `sourceIds`, `sourceSnapshots`), package
  provenance (`provenance`, `sourceProvenance`), capability classification,
  non-consuming status (`consumption`), and truthful `total`, `returned`,
  `truncated`, and `completeness` flags (`completeness` is never `"full"` when
  limited).
- Preserves provider-qualified identities `(provider, registry, name, version,
  revision, variant, id)` across all supported providers (`cx`, `cx-index`,
  `vcpkg`, `bcr`, `xmake`, `conan`, `homebrew`, `conda-forge`, `winget`,
  `scoop`, `choco`), provider-specific version rules, and raw conditional
  dependency observations.
- Enforces bounded regular-file descriptor reads, bounded gzip decompression,
  JSON depth limits, symlink/reparse-point refusal, path-traversal refusal, and
  clear `cx-catalog-query-error/1` errors for unsupported formats or malformed
  inputs.

What this tool **does not** do:

- Performs **no network access** and **no cryptographic hash verification**
  (neither snapshot/shard SHA-256 verification nor source/archive digest
  verification; use [`tools/upstream_catalog.py`](../tools/upstream_catalog.py)
  `validate` when cryptographic integrity verification is required).
- Does **not** merge same-name packages across providers or registries.
- Does **not** execute upstream recipes, evaluate platform/feature conditionals,
  or perform fake dependency resolution.
- Does **not** allow consumption, downloading, unpacking, or installing of
  `metadata-only` (or any other) records.
- Does **not** replace the future native C++ `cx` client integration for
  `01.20`–`01.23`.

## CLI Usage

Every subcommand takes one or more explicit `--catalog PATH` (or `--snapshot PATH`)
arguments and writes a single JSON object to stdout (`0` on success, `1` with
`cx-catalog-query-error/1` on handled errors; `argparse` syntax errors exit `2`
on stderr).

```sh
# Exact or substring search across multiple explicit local catalog snapshots
python -I tools/catalog_query.py search \
  --catalog path/to/vcpkg-catalog \
  --catalog path/to/bcr-catalog \
  --query fmt \
  --limit 25

# Exact name search (returns each provider/registry record separately)
python -I tools/catalog_query.py search \
  --catalog path/to/unified-catalog \
  --name fmt \
  --exact

# Show detailed metadata, source snapshot identity, capability, and version rules
python -I tools/catalog_query.py show \
  --catalog path/to/unified-catalog \
  vcpkg:fmt

# Inspect provider-qualified versions, revisions, variants, and release lists
python -I tools/catalog_query.py versions \
  --catalog path/to/unified-catalog \
  --provider conda-forge \
  --name nlohmann_json \
  --limit 50

# Inspect raw declared and conditional dependency observations without resolution
python -I tools/catalog_query.py dependencies \
  --catalog path/to/unified-catalog \
  --provider vcpkg \
  --name spdlog \
  --role target
```

### Subcommands and Options

| Subcommand | Required selector | Purpose |
| --- | --- | --- |
| `search` | None (filters optional) | Substring (`--query`) or exact (`--name`, `--exact`, `--locator`, `--id`) search with compact summaries (`--include-package` adds full `cx-package/1`). |
| `show` | Positional `package`, `--name`, `--locator`, or `--id` | Full provider-qualified record view including `versionRules`, `declaredDependencies`, `rawDependencyObservations`, `releases`, and `package`. |
| `versions` | Positional `package`, `--name`, `--locator`, or `--id` | Groups versions strictly by `(provider, registry, name)` and lists deterministic version/revision/variant entries and `declaredReleases`. |
| `dependencies` | Positional `package`, `--name`, `--locator`, or `--id` | Returns `dependencyResolution.resolved: false`, raw `declaredDependencies` (filterable by `--role`), and provider-specific `rawDependencyObservations`. |

Common filter and bound flags:

- `--catalog PATH` / `--snapshot PATH` (repeatable, required): explicit local `cx-upstream-catalog/1` directory.
- `--provider NAME`, `--registry NAME`, `--name NAME`, `--version VER`, `--target TARGET`, `--capability KIND`, `--id SHA256`, `--locator LOCATOR`, `--exclude-yanked`.
- `--limit N`: result cap (`1..10000`, default `100`). Bounded sorting keeps at most `2 * limit` items in memory while counting exact `total` matches across scanned shards.
- Lowering-only resource bounds: `--max-manifest-bytes` (`32 MiB`), `--max-shard-compressed-bytes` (`64 MiB`), `--max-shard-uncompressed-bytes` (`64 MiB`), `--max-record-bytes` (`1 MiB`), `--max-records-scanned` (`5,000,000`), `--max-shards-scanned` (`4,096`), `--max-json-depth` (`64`).

## Supported Producer Inputs and Provider Semantics

Reads `cx-upstream-catalog/1` snapshots built by
[`tools/upstream_catalog.py`](../tools/upstream_catalog.py) from the supported
collectors and adapters:

| Provider | Preserved Identity / Version Rules | Preserved Raw Conditional Observations |
| --- | --- | --- |
| `vcpkg` | `version` (`#N` port-version), `revision` (`port-version`, `git-tree`), `vcpkg.versionKind` | `features`, `default-features`, `supports`, `dependencies[].condition` / `role` |
| `bcr` | Module `version`, `yanked`, `bcr.yankedReason`, `releases[]`, `compatibilityLevel` | `bcr.module` (`bazelDeps`, `useExtension`, `overrides`, `bazelCompatibility`) |
| `xmake` | Observed literal `version` / `"unknown"`, `xmake.versionExtraction` | `xmake.rawRecipe` noted as uninterpreted (`dependencies` left empty) |
| `conan` | `version`, `revision` (RREV or `null`), `conan.reference`, `conan.packageId` | `conan.dynamicMetadata`, raw requires fields when present |
| `homebrew` | Literal `version` / `"unknown"`, integer `revision`, `kind` (`formula`/`cask`), `target`, `variation` | `dependencyObservations`, `dependencySemanticCoverage`, `platformConditions`, `dynamicExpressions` |
| `conda-forge` | `(version, subdir, build, buildNumber, archiveFormat)` tuple, `yankedInRepodata` | `conda-forge.rawRecord.depends`, `conda-forge.rawRecord.constrains`, `matchSpec` |
| `winget` | `PackageIdentifier` name, `version`, `installers` count, `selectedArchitecture` | `targetsEvaluated`, `dependenciesEvaluated`, manifest `Dependencies` |
| `scoop` | Bucket manifest `version`, `architectures` | `suggest`, `uninterpretedFeatures`, `manifest.depends`, `manifest.suggest` |
| `choco` | NuGet `version`, `isLatestVersion`, `isAbsoluteLatestVersion`, `isPrerelease`, `listed` | `rawRecord.dependencies` / `Dependencies`, `nuspec.parsed.dependencies` |
| `cx` / `cx-index` | Semver `version`, `exports`, `withdrawalReason`, `metadataTarget` | `cx.manifest` `target` / `feature` overlays, `cxIndex.rawRelease.dependencies` |

If pointed at a collector directory (`ingest.json`, `collection.json`) or legacy
`cx-index/1` directory (`index.json`) without `catalog.json`, the CLI fails with
`error.code == "unsupported_format"` rather than guessing or reading partial
unindexed formats.

## Inline Machine-Readable Query Result Contract

Shared schema files under `schema/` are unchanged. The maintained query result
contract (`cx-catalog-query-result/1`, defined inline in
`tools/catalog_query.QUERY_RESULT_CONTRACT`) has the following top-level shape:

```json
{
  "format": "cx-catalog-query-result/1",
  "schema": 1,
  "ok": true,
  "command": "search | show | versions | dependencies",
  "queryPolicy": {
    "mode": "offline-metadata-query",
    "allowsConsumption": false,
    "executesRecipes": false,
    "resolvesDependencies": false,
    "mergesCrossProvider": false,
    "networkAccess": false,
    "hashVerification": false
  },
  "catalogs": [
    {
      "catalogIndex": 0,
      "catalogPath": "path/to/catalog",
      "format": "cx-upstream-catalog/1",
      "schema": 1,
      "snapshotId": "<64-hex>",
      "producer": {"tool": "cx-upstream-catalog", "version": "1.0.0"},
      "compression": "none | gzip",
      "coverage": {"scopeBasis": "declared-sources-only", "status": "complete | partial | blocked | sample"},
      "summary": {},
      "sources": [],
      "shardsScanned": 1,
      "shardsTotal": 1
    }
  ],
  "filters": {},
  "limit": 100,
  "total": 1,
  "returned": 1,
  "truncated": false,
  "completeness": "limited | partial | snapshot-complete",
  "scanStats": {
    "catalogsLoaded": 1,
    "shardsScanned": 1,
    "shardsTotal": 1,
    "recordsScanned": 1
  },
  "items": []
}
```

Key contract invariants:

- **Completeness vs. truncation**: When `total > returned`, `truncated` is
  `true` and `completeness` is `"limited"` (never `"full"`). `"snapshot-complete"`
  is emitted only when `truncated` is `false` and every queried catalog declares
  `coverage.status == "complete"`.
- **Consumption guard**: Every returned item carries `capability` and
  `consumption` with `consumption.allowed: false`, `consumption.queryOnly: true`,
  and `consumption.status == "refused-metadata-only"` whenever
  `capability.metadataOnly` is `true` or `package.source` is `null`.
- **Error contract (`cx-catalog-query-error/1`)**: Handled failures emit
  `{"format": "cx-catalog-query-error/1", "schema": 1, "ok": false, "error": {"code": "...", "message": "..."}}`
  with error codes `invalid_arguments`, `missing_input`, `unsafe_path`,
  `unsupported_format`, `malformed_input`, and `bounds_exceeded`.

## Implementation Status

This implementation and documentation were authored for ROADMAP `01.20`/`01.22`
and are **explicitly untested**: no Python execution, test suite, compilation,
static check, validation, or hash/digest verification was run for this change.
