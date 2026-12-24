# Catalog Index Lookup Implementation (ROADMAP 01.20)

## Overview

`cx::upstream_native::query_catalog_index(const Path& database, const Query& query)` in [`src/catalog_index_query.cpp`](../src/catalog_index_query.cpp) executes read-only SQLite lookups against local catalog index databases and delegates operation/ranking/projection semantics to `cx::upstream_native::query_catalog`.

## SQLite Contract & Read-Only Enforcement

- **Open Mode**: Opens `database` strictly with `SQLITE_OPEN_READONLY` (after verifying existence, non-directory path, and file size against `Bounds::max_total_bytes`), checks `sqlite3_db_readonly(db, "main") == 1`, and executes `PRAGMA query_only = ON;`.
- **Schema Verification**: Verifies presence of `metadata` (`key`, `value`) and `records` (`id`, `provider`, `registry`, `name`, `version`, `capability`, `record`) tables via `sqlite_master` and `PRAGMA table_info(...)`. Missing tables or columns raise `catalog.index.invalid_schema` via `cx::fail`.
- **Metadata Validation**: Reads `metadata` within bounded row/byte limits and requires:
  - `format`: exact literal `"cx-local-catalog-index/1"` (rejects missing or unknown formats with `catalog.index.unsupported_format`).
  - `snapshot`, `coverage`, `manifest`: bounded JSON strings parsed with nesting-depth validation (`Bounds::max_depth`) and size limits (`Bounds::max_manifest_bytes`).
- **No Silent Fallback**: Missing files, non-SQLite files, unsupported formats, missing metadata keys, or corrupt JSON records fail explicitly with string `cx::fail` error codes.

## Parameterized Querying, Bounds & Reconstitution

- **Identity Filters**: Non-empty `Query` identity fields (`id`, `provider`, `registry`, `name`, `version`) are translated into parameterized `WHERE` predicates bound with `sqlite3_bind_text(..., SQLITE_TRANSIENT)` after NUL-byte and length checks.
- **Ordering & Bounds**: Rows are read in `ORDER BY rowid ASC` insertion order with `LIMIT max_records + 1` so exceeding `Bounds::max_records` triggers `catalog.index.too_many_records` instead of silent truncation. Cumulative read bytes are bounded by `Bounds::max_expanded_bytes`.
- **Source Identity & Provenance**: Reconstitutes `Catalog` with `root` resolved from `snapshot`/`manifest` source fields (or `database` path if absent), `manifest`, `coverage`, and parsed `records`, then calls `query_catalog({catalog}, query)` and attaches `snapshot` and `coverage` provenance to the returned JSON object.
