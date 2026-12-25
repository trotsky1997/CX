# Canonical metadata-only envelope consistency

01.27/01.29 local canonical importer scope. CX observation views are
metadata-only. Recognized envelope flags, when present, have exact boolean
semantics: consumptionAllowed/resolverAuthorized/materialized must be false;
metadataOnly must be true. Missing flags remain compatible with legacy local
metadata views; actual records still require capability=metadata-only and
receive a separate denied material-authorization row. Do not reinterpret
arbitrary nested source metadata as CX envelope fields. This check applies
to view, manifest, source, coverage, record, package and observed envelopes;
explicit dimension boundaries follow the same contract. Contradictory
declarations are rejected, not silently rewritten. Existing immutable
published observations are not migrated or reclassified.

[SQLite JSON functions](https://www.sqlite.org/json1.html#jtype) distinguish
JSON booleans from numeric/string values; the independent SQL trace observes
those exact JSON types alongside the existing strict authorization column.
No material download, installer, resolver, network, HTTP, or historical
data rewrite is involved.

Unit: `python3 -I cx-index/db/tests/test_metadata_contract.py -v`.
Independent SQL authorization and pinned export trace:
`python3 -I cx-index/db/tests/test_metadata_contract_trace.py -v`.
Fixed local fixture, no upstream claims. Actual Linux SQLite 3.55.0: unit 1/1, independent SQL
authorization/export trace 1/1, affected existing import/native yank/coverage
unit regressions 3/3 passed.
