# Canonical exact variant ABI assertion query

01.27 P1 derived variant index slice. Local trusted function
`variant_query.variant_abi_page(db, snapshot, state, value=None, limit=25, cursor=None)`
matches exact canonical typed ABI coordinates already stored in the variant
table: known string (including empty), unknown and not-applicable. A release
without any associated variant is not an unknown-ABI variant. Only observed
metadata-only records of an explicit published snapshot participate.
Return the original variant key coordinate, source registry/provider/scope
and checkpoint, OS/architecture and ABI tags. This is exact source metadata,
not inferred target compatibility, artifact availability or authorization.

The local structured continuation is tied to the snapshot, exact typed
query, limit (1–100) and actual matching record/scope position. Reads use
one read-only transaction and SQLite [row-value ordering](https://www.sqlite.org/rowvalue.html);
[JSON type semantics](https://www.sqlite.org/json1.html) distinguish exact values
from absent/null. No public opaque cursor, C++ route, CLI or upstream parity,
global complete inventory or benchmark claims.

Unit `python3 -I cx-index/db/tests/test_variant_query.py -v` and independent
SQL ancestry/tagged-state/retained-membership trace
`python3 -I cx-index/db/tests/test_variant_query_trace.py -v`.
Actual SQLite with fixed locally supplied fixtures only. Actual Linux SQLite 3.55.0: unit 1/1 and independent SQL
ancestry/tagged ABI/history trace 1/1 passed.
