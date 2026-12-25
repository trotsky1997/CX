# Canonical SQLite exact feature assertion query

01.27 P1 derived feature index scoped. The trusted local function
`feature_query.feature_page(db, snapshot, feature, limit=25, cursor=None)`
reads the existing observation-owned feature facts in the explicit published
snapshot. Exact case-sensitive feature name, active observed metadata-only
memberships, provider/registry/scope and source checkpoint remain separate.
The default state is source assertion (enabled/disabled/unknown), not
an installed state or solver result. Absence is not a verified negative
feature inventory; coverage remains represented assertions only.

Read-only own transaction, BINARY stable record and scope ordered keyset,
limit 1–100, next cursor bound to the snapshot/filter/limit and actual
position. Cursor is a local structured continuation, not an externally
authenticated/opaque HTTP cursor. No mutation, payload download,
authorization or external publishing. SQLite [row value comparisons](https://www.sqlite.org/rowvalue.html)
describe the ordered window contract; [transaction isolation](https://sqlite.org/isolation.html)
preserves a consistent read. No benchmark, index performance or global
completeness claims.

Unit: `python3 -I cx-index/db/tests/test_feature_query.py -v`.
Independent SQL source/feature/authorization/retained membership trace:
`python3 -I cx-index/db/tests/test_feature_query_trace.py -v`.
Fixed source-shaped local database only, no live upstream, native/C++ route,
HTTP or CLI parity. Actual Linux SQLite 3.55.0: unit 1/1 and independent
snapshot/SQL evidence trace 1/1 passed.
