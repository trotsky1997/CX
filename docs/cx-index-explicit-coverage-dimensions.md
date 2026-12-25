# Canonical source coverage dimensions

01.27/01.29 importer/exporter scope. A source may now provide the same
`coverageDimensions` shape that the canonical exporter emits: exactly
current/history/target, each with status, object boundary, observedCount,
and nullable issue. Current must match the actual input declaration and
record count, then gains the existing dependency-projection annotation.
Historical and target dimensions retain explicit caller-declared facts
without inventing observations or material authorization. Without this field,
history/target remain unknown. As before, this local importer does not
establish the truth of independently unobserved upstream statements.
The comparison rejects contradictory declared fields and changed same-token
coverage in any dimension; all writes roll back under the existing stage
transaction. Active-view re-import is supported when current counts match;
a historical/withdrawn export is not a complete restoration archive.

Primary SQLite reference: [JSON functions and operators](https://www.sqlite.org/json1.html),
especially exact JSON type checks for object boundary storage and
[transaction semantics](https://www.sqlite.org/lang_transaction.html).
Production SQL coverage schema and snapshot publication remain unchanged.

Unit: `python3 -I cx-index/db/tests/test_coverage_dimensions.py -v`;
independent SQL join, pinned export and fresh DB re-import:
`python3 -I cx-index/db/tests/test_coverage_dimensions_trace.py -v`.
Fixed locally declared fixture, not actual upstream observations or HTTP.
Actual Linux SQLite 3.55.0: unit 1/1, independent SQL/export/re-import
trace 1/1, directly affected existing replay tests 2/2 passed.
