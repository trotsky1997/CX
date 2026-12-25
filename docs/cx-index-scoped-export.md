# Scoped canonical SQLite export

01.27/01.29 local read/export slice. The pinned exporter accepts an explicit
`source_scope=(provider,registry,scope)`, or Python CLI
`--source-scope PROVIDER REGISTRY SCOPE` with `--snapshot ID`.
Exact source identity is selected from the requested published snapshot, not
the active pointer, and only that scope's memberships participate in the
row budget. A missing source is an error rather than an empty confirmed
registry. Same provider/registry with another scope is independent. Active
records and retained not-observed/lifecycle records continue to use the
existing active view contract; coverage carries explicit selection and never
global completeness. Unfiltered export is unchanged. Metadata only; no
installation permission, upstream fetch, external publication or compressed
native shard/CLI parity claim.

The query uses bound values rather than interpolated user strings, and
scope and members share the existing read-only transaction.
See [SQLite SELECT](https://www.sqlite.org/lang_select.html) for WHERE,
ORDER BY and LIMIT semantics; [transactions](https://www.sqlite.org/lang_transaction.html)
for the consistent reader snapshot.

Unit: `python3 -I cx-index/db/tests/test_scoped_export.py -v`.
Independent SQL trace and actual local exporter subprocess:
`python3 -I cx-index/db/tests/test_scoped_export_trace.py -v`.
Fixed local fixtures only. Actual Linux SQLite 3.55.0: unit 1/1, independent SQL/local
Python CLI trace 1/1, existing affected unfiltered export 1/1 passed.
Initial unit/trace also passed before cloud disconnect; restored source
re-run preserves actual raw results.
