# Chocolatey / NuGet Offline Feed Export Collector

[`tools/chocolatey_catalog.py`](../tools/chocolatey_catalog.py) implements an
offline bulk metadata collector for prepared **local** Chocolatey / NuGet
community feed export pages, feeding normalized `cx-package/1` batches into the
existing [`cx-upstream-ingest/1` producer](upstream-catalog.md). It is a
maintainer-side source tool and adds no runtime dependency for ordinary CX
users.

This collector never performs HTTP requests or unbounded feed crawling, and it
never downloads, extracts, or executes `.nupkg` archives, `.msi`/`.exe`
installers, or PowerShell scripts (`chocolateyInstall.ps1`, etc.).

## Command and Python API

```sh
python -I tools/chocolatey_catalog.py \
  --manifest /absolute/local/export/manifest.json \
  --out /absolute/new/choco-collection

python -I tools/upstream_catalog.py build \
  --ingest /absolute/new/choco-collection/ingest.json \
  --out /absolute/new/catalog-snapshot
```

CLI options:

- `--manifest PATH` (required): local `cx-chocolatey-export-manifest/1` JSON file.
- `--out PATH` (required): new immutable output collection directory.
- `--url URL` (optional): credential-free HTTPS feed URL; if also declared in `manifest.feedUrl`, both must match.
- `--registry NAME` (default `choco`): logical CX registry identifier (`^[a-z0-9][a-z0-9._-]{0,63}$`).
- `--require-complete`: fail with `error.code == "coverage"` unless `coverage.status == "complete"` (no continuation gaps, truncation, subset scope, or item/nuspec failures).
- `--max-*`: optional integer upper bounds (`--max-manifest-bytes`, `--max-page-bytes`, `--max-nuspec-bytes`, `--max-total-input-bytes`, `--max-output-bytes`, `--max-record-bytes`, `--max-pages`, `--max-records`, `--max-packages`, `--max-xml-nodes`, `--max-depth`), which can only be lowered below the built-in defaults.

Python API:

```python
collect(
    manifest_path,
    output,
    *,
    url=None,
    registry="choco",
    bounds=None,
    require_complete=False,
)
```

Successful runs print `cx-chocolatey-collect-result/1` JSON to stdout and exit
`0`; handled argument, bounds, path, integrity, conflict, malformed-input, or
coverage errors print `cx-chocolatey-collect-error/1` JSON and exit `1`.

## Local Export Manifest Contract (`cx-chocolatey-export-manifest/1`)

All paths inside the manifest must be canonical relative POSIX paths inside the
manifest's directory; symlinks, reparse points, and path traversal (`..`) are
rejected.

```json
{
  "format": "cx-chocolatey-export-manifest/1",
  "schema": 1,
  "exportId": "choco-community-2026-12-22",
  "feedUrl": "https://community.chocolatey.org/api/v2",
  "scope": "current-and-history",
  "totals": {
    "declaredPages": 2,
    "declaredRecords": 100,
    "declaredPackages": 45,
    "serverTotalUnknown": false
  },
  "continuation": {
    "complete": true,
    "truncatedFinalPage": false,
    "nextToken": null,
    "nextUrl": null,
    "gaps": []
  },
  "coverage": {
    "currentCatalog": true,
    "historicalVersions": true,
    "latestOnly": false
  },
  "pages": [
    {
      "pageIndex": 0,
      "path": "pages/page-0000.json",
      "format": "json",
      "sourceUrl": "https://community.chocolatey.org/api/v2/Packages?$top=50",
      "expectedCount": 50,
      "nextUrl": "https://community.chocolatey.org/api/v2/Packages?$skiptoken=p1",
      "sha256": "..."
    }
  ],
  "nuspecs": [
    {
      "path": "nuspecs/7zip.24.09.nuspec",
      "id": "7zip",
      "version": "24.09",
      "sourceUrl": "https://community.chocolatey.org/api/v2/package/7zip/24.09",
      "sha256": "..."
    }
  ]
}
```

### Supported Page Shapes

1. **Documented JSON export shape** (`format: "json"`):
   - Top-level array of item objects, or an object containing one items array under `items`, `packages`, `data`, `results`, or OData `d.results`, plus optional page metadata (`nextUrl` / `nextPageUrl` / `@odata.nextLink`, `continuationToken` / `nextToken` / `skipToken`, `truncated`, `declaredCount` / `expectedCount` / `@odata.count` / `count`).
   - Per-item fields supported and retained verbatim in `choco.rawRecord`:
     - `id` (or `Id`, `packageId`) and `version` (or `Version`, `normalizedVersion`)
     - `description` (or `Description`, `summary`)
     - `dependencies` (array of dependency/group objects or strings, or NuGet/OData pipe-delimited string)
     - `listed` (or `Listed`, `isListed`)
     - `download` (URL string or object with `url`, `sha256`/`sha384`/`sha512`, `packageHash`, `packageHashAlgorithm`, `packageIntegrity`, `size`/`packageSize`, `filename`)
     - `material` (raw metadata object/array/string describing installer/script/archive characteristics without executing or unpacking them)
     - Optional `nuspecPath`, inline `nuspec` XML, `title`, `authors`, `owners`, `license`/`licenseUrl`, `projectUrl`/`homepage`, `isLatestVersion`, `isAbsoluteLatestVersion`, `isPrerelease`, `published`, `tags`, `entryUrl`.
2. **Atom / OData v2 XML export shape** (`format: "atom-xml"`):
   - Parsed strictly with Python's stdlib `xml.parsers.expat` with `DOCTYPE`, DTD, custom entities, external entity references, node count (`maxXmlNodes`), and depth (`maxDepth`) bounded and enforced.
   - Reads `<feed>`, `<link rel="next" href="..."/>`, `<count>`, and `<entry>` / `<properties>` (`Id`, `Version`, `Description`, `Dependencies`, `Listed`, `PackageHash`, `PackageHashAlgorithm`, `PackageSize`, `<content src="..."/>`, etc.), retaining parsed entry properties in `choco.rawRecord`.
3. **Optional raw `.nuspec` metadata**:
   - Supplied via `manifest.nuspecs[]`, item `nuspecPath`, or inline `nuspec` XML, parsed with the same bounded safe XML reader, identity-checked against `(lower(id), version)`, and retained with `rawXml`, `parsed`, `sha256`, and `sourceUrl` under `choco.nuspec`.
   - Unmatched manifest `.nuspec` entries are explicitly reported as failures rather than silently dropped.

## Enumeration, Conflicts, Coverage, and Boundaries

- **Full supplied-page enumeration & conflict rejection**: Every supplied page is read and validated. Same-page duplicate `(lower(id), version)` coordinates always fail with `error.code == "conflict"`. Cross-page duplicate `(lower(id), version)` coordinates fail with `error.code == "conflict"` whenever normalized content, id casing, `rawRecord`, or attached `.nuspec` hash differs; exact-identical cross-page overlaps are collapsed and counted in `counts.duplicateCoordinatesCollapsed` with all `observedPageCoordinates` retained.
- **Partial vs. complete coverage rules**: `coverage.status` is `"partial"` (never `"complete"`) whenever:
  - `scope == "subset"`,
  - `continuation.complete` is false or omitted,
  - `pageIndex` has gaps or does not start at `0`,
  - `pages` count disagrees with `totals.declaredPages`,
  - an intermediate page's `nextUrl` / `nextToken` disagrees with the following page,
  - the final supplied page retains an unfollowed `nextUrl` or `nextToken` (or `continuation.nextToken`/`nextUrl` is set),
  - `continuation.truncatedFinalPage` or any page `truncated` is true, or a page has fewer items than `expectedCount`/`declaredCount`,
  - `totals.serverTotalUnknown` is true, neither `declaredRecords` nor `declaredPackages` is supplied, or collected counts fall short of declared totals,
  - any per-item or unmatched-`.nuspec` failure occurred.
  Collecting more records or packages than declared totals fails immediately with `error.code == "coverage"`.
- **Package versions vs. binary platform coverage & consumer readiness**:
  - All collected `cx-package/1` records set `"source": null`, `"dependenciesResolved": false`, `"choco.mode": "metadata-only"`, `"choco.executesInstaller": false`, `"choco.scriptsInterpreted": false`, `"choco.targetsEvaluated": false`, and `"choco.binaryPlatformCoverage": false`.
  - `coverage.targets` is always `[]`.
  - Enumerating feed pages and package versions does **not** verify ABI compatibility, target platform binaries, archive extraction, or consumer readiness.
- **Unavailable server-wide and history boundaries**:
  - Feed exports capture only the prepared local pages supplied at export time. Server-wide deletion, package moderation/unlisting outside the export, unlisted historical versions absent from the selected endpoint, and runtime URLs resolved inside `chocolateyInstall.ps1` are unavailable offline and are explicitly recorded in `collection.json` (`boundaries.unavailableServerWideAndHistoryBoundaries`).

## Output Files, Bounds, and Atomic Publication

The immutable output directory contains:

| File | Contents |
| --- | --- |
| `records.jsonl` | Deterministically sorted `cx-package/1` records (`provider: "choco"`). |
| `history.jsonl` | Per-package deterministic version inventories observed in the export. |
| `ingest.json` | Validated `cx-upstream-ingest/1` manifest for [`tools/upstream_catalog.py`](../tools/upstream_catalog.py). |
| `collection.json` | Counts, page inventory, explicit `boundaries`, `failures`, `inputs`, file hashes, and `collectionId`. |

Default upper bounds (`16 MiB` manifest, `32 MiB` page, `4 MiB` `.nuspec`, `256 MiB` total input/output, `1 MiB` record, `10,000` pages, `500,000` records, `200,000` packages, `500,000` XML nodes, depth `64`) are enforced via descriptor-bounded reads and can only be lowered via CLI/API arguments. Publication writes and `fsync`s files in a private sibling staging directory before an exclusive rename via `upstream_catalog._rename_snapshot_exclusive`, preserving existing identical collections idempotently and rejecting differing/corrupt existing directories.

## Implementation State

This source implementation and documentation were written for roadmap 01.19 and
have **not** been executed or tested. No collector, producer, digest, validation,
or test command was run for this change, and no live feed snapshot counts are
claimed.
