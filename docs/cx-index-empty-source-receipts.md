# CX-Index canonical empty-source receipts

01.27/01.29 scoped importer draft. An explicitly declared empty source is
not the absence of an input. Canonical import stores the actual parsed source
declaration as a local JSON document and one ingestion page, with zero
observation rows. The declared current coverage remains distinct from the
receipt state: complete/partial/blocked/failed are represented; unknown
coverage produces a partial receipt. No claim of independently observed
upstream completeness or deletion is inferred. Existing archived empty
checkpoints without declaration receipts are not retroactively rewritten.
New repeated tokens must retain the exact stored declaration; a changed
source identity under that token is rejected atomically.

The document/page/coverage/checkpoint and candidate writes share the
existing transaction; the separate publication CAS still gates exposure.
SQLite's [transaction semantics](https://www.sqlite.org/lang_transaction.html)
specify one simultaneous writer and explicit BEGIN IMMEDIATE/COMMIT/ROLLBACK.
A complete page contains the actual source declaration, not a fabricated
record/material authorization. Export continues to emit no active records
and no global completeness assertion.

Unit test: `python3 -I cx-index/db/tests/test_empty_source.py -v`.
Independent actual SQL receipt trace:
`python3 -I cx-index/db/tests/test_empty_source_trace.py -v`.
Tests exercise fixed local declarations; not upstream downloads, HTTP,
offline CLI parity or a full registry crawl. First trace invocation under Python isolated mode could not import the local
fixture module; the fixture directory is now explicitly resolved. Actual Linux Python SQLite 3.55.0 unit 1/1 and independent
SQL receipt trace 1/1 passed: five sealed checkpoints, zero observations,
zero search records.
