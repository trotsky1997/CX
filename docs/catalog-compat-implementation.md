# Native Index Catalog Compatibility (`ROADMAP 01.20`)

## Overview

`cx::upstream_native::native_index_catalog(const Path& index, const Bounds& bounds)` adapts a local `cx-index/1` `index.json` file (or directory containing `index.json`) into a `cx::upstream_native::Catalog` of `cx-upstream-record/1` observation records.

Implemented in `src/catalog_native_compat.cpp` against the declaration in `src/catalog_flow.hpp`.

## Input & Safety Bounds

- **Input path resolution**: Accepts either an ordinary regular file (`index.json`) or an ordinary directory containing an ordinary regular `index.json`.
- **No symlinks**: Inspects paths via `std::filesystem::symlink_status` and fails via `cx::fail` if the input path or `index.json` is a symlink or non-ordinary file type.
- **Byte and depth bounds**:
  - Enforces `std::min(bounds.max_manifest_bytes, bounds.max_total_bytes)` against both `file_size` and streamed read byte count.
  - Validates JSON structural nesting depth against `bounds.max_depth` before parsing.
  - Enforces `bounds.max_records` across normalized release entries.

## Schema & Normalization Mapping

Expected `cx-index/1` shape:

```json
{
  "packages": {
    "<name>": {
      "owner": "<owner>",
      "versions": [
        {
          "version": "<version>",
          "cpp": "...",
          "exports": [],
          "metadataTarget": "...",
          "source": {},
          "dependencies": [],
          "yanked": false
        }
      ]
    }
  }
}
```

If `"format"` is present at the root, it must equal `"cx-index/1"`. Each release entry produces one `cx-upstream-record/1` object:

- `id`: `"<name>@<version>"` (checked for uniqueness within the index).
- `identity`: `provider` (`"cx"`), `registry` (from top-level `registry`/`label` if provided, otherwise the supplied `index` path), `name`, `version`, and `nativeId` (`"<name>@<version>"`).
- `observed`: observation provenance (`nativeId`, `sourceFormat: "cx-index/1"`, `indexPath`, `yanked`, `metadataOnly: true`, `verified: false`, `resolverAuthorized: false`).
- `package` (`cx-package/1`): preserves `name`, `version`, optional `owner`, `cpp`, `metadataTarget`, `yanked`, the complete verbatim `release` object, `source`, `exports`, and `dependencies`.

## Observation Boundaries

- **Native published metadata only**: `Catalog::coverage` records `mode: "native-published-metadata-only"` and flags `metadataOnly: true`, `sourcePayloadsRead: false`, `digestsComputed: false`, `digestsVerified: false`, `versionsNormalized: false`, and `resolverAuthorized: false`.
- **Opaque digests & verbatim versions**: No digests are computed or checked, no source payloads are read, and version strings are preserved verbatim without normalization.
- **Resolver authority**: Converting `cx-index/1` entries into `cx-upstream-record/1` observations does not authorize package consumption; native record consumption remains handled by the original native resolver.
