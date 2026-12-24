# Local SQLite Catalog Index Implementation (Roadmap 01.22)

## Scope

Implements `cx::upstream_native::index_catalog(const Catalog&, const Path& database)` declared in `src/catalog_flow.hpp` within `src/catalog_local_index.cpp`.

## SQLite Schema & Metadata Contract

Uses fixed table identifiers (`metadata` and `records`) and prepared SQL statements:

- `metadata(key TEXT PRIMARY KEY, value TEXT NOT NULL)`
  - `format`: literal string `cx-local-catalog-index/1`
  - `snapshot`: serialized JSON snapshot summary (`format`, `root`, `schema`/`version`/`snapshot_id`/`source` when present, `partial`, `status`, `record_count`, `duplicates_skipped`, `providers`)
  - `coverage`: serialized raw `Catalog::coverage` JSON
  - `manifest`: serialized raw `Catalog::manifest` JSON
- `records(id TEXT PRIMARY KEY, provider TEXT, registry TEXT, name TEXT, version TEXT, capability TEXT, record TEXT NOT NULL)`
  - Normalized optional text fields (`provider`, `registry`, `name`, `version`, `capability`) bound as `NULL` when empty
  - `record` stores the preserved raw JSON serialization of each catalog entry

## Identity, Bounds, and Partial-Status Rules

- **Bounds enforcement**: Validates manifest, coverage, snapshot, and per-record byte sizes, JSON nesting depth, cumulative serialized payload size, and record count against `Bounds` defaults before/during indexing.
- **No cross-provider merge**: Records from different providers remain separate rows. When `id` is omitted, a deterministic percent-encoded composite identity (`cx:record:p=...&r=...&n=...&v=...`) is constructed without hashing.
- **Contradictory duplicate detection**: Duplicate `id` values with differing `provider`, `registry`, `name`, `version`, `capability`, or raw record JSON fail via `cx::fail("catalog.index.contradictory_record_identity", ...)` with conflicting indices and field details. Exact identical duplicate records are skipped and counted in `duplicates_skipped`.
- **Coverage preservation**: Preserves `coverage` and `partial`/`status` fields without claiming a full upstream catalog. No hash utilities are called and no recipes are executed.

## Transaction & RAII Safety

- `SqliteDb`, `SqliteStmt`, and `SqliteTransaction` manage database handles, prepared statements, and transaction lifetime via RAII.
- Indexing executes inside `BEGIN IMMEDIATE` ... `COMMIT`. Statements are finalized in an inner scope prior to commit/rollback.
- On failure, explicit rollback is executed; if rollback itself fails, `cx::fail("catalog.index.rollback_failed", ...)` surfaces both the rollback failure and the original error.

## Error Codes

All error paths invoke `cx::fail` with string error identifiers under `catalog.index.*` (`invalid_path`, `invalid_manifest`, `invalid_coverage`, `invalid_records`, `invalid_record`, `invalid_string`, `invalid_json`, `missing_record_identity`, `contradictory_record_identity`, `record_limit_exceeded`, `depth_limit_exceeded`, `size_limit_exceeded`, `filesystem_error`, `directory_create_failed`, `open_failed`, `begin_failed`, `schema_failed`, `clear_failed`, `prepare_failed`, `bind_failed`, `execute_failed`, `reset_failed`, `commit_failed`, `rollback_failed`).

## Verification Status

Source-only deliverable; uncompiled and untested in this environment.
