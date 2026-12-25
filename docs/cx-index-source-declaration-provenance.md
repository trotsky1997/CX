# Nonempty canonical checkpoint source provenance

01.27/01.29 local canonical importer/exporter. Preserve the actual parsed
source envelope as a raw declaration document on every newly imported
checkpoint, including nonempty sources. The declaration does not create
an additional record or page when real record pages already exist. Exact
same-token replay includes the declaration; changed explicit source snapshot
identity is a conflict rather than silently replacing evidence. The original
source snapshot object and ID now survive pinned export, including a
retained-only source scope not refreshed in a later snapshot. A stored
declaration must agree with the source scope and record owner. Older
immutable checkpoints without a declaration retain the existing derived-scope
fallback; no historical mutation or reconstructed provenance.

The original source snapshot identity is caller-supplied evidence, not
independently verified upstream history. Availability, source checkpoint,
and denied material authorization remain independent; retained records are
not promoted to active export. Existing coverage projection remains explicit.
See SQLite [isolation](https://sqlite.org/isolation.html) and
[transaction control](https://www.sqlite.org/lang_transaction.html) for
reader consistency and write atomicity.

Unit: `python3 -I cx-index/db/tests/test_source_provenance.py -v`.
Independent SQL receipt/retained-only pinned export:
`python3 -I cx-index/db/tests/test_source_provenance_trace.py -v`.
Fixed local source fixture, no upstream fetch, HTTP, native shard or
installer parity. Actual Linux SQLite 3.55.0: unit 1/1, independent SQL
trace 1/1, affected existing importer/empty/export/native yank/coverage
re-import regressions 5/5 passed.
