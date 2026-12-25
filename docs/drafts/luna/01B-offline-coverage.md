# 01B — Offline metadata-only coverage and cursor interpretation

## Reader contract

This is a source-scoped, offline interpretation of the checked-in
[`snapshot-cursor-contract.json`](../../../cx-index/fixtures/snapshot-cursor-contract.json)
fixture. It documents what a reader may conclude from a published metadata
view; it does not claim a complete global package index, installability, or a
public CLI/API.

The relevant implementation boundary is the canonical SQLite reader/publication
model in [`cx-index/db/README.md`](../../../cx-index/db/README.md), especially
the `coverage`, `source_checkpoint`, `ingest_page`, and stable keyset-read
descriptions. The bounded ingestion rules are implemented in
[`cx-index/db/ingest_view.py`](../../../cx-index/db/ingest_view.py); the fixture
runner below deliberately checks only the supplied JSON contract and does not
pretend to invoke those internals.

## What the fixture proves

For both `S1` and `S2`, the top-level and every source coverage object says
`status: partial` and `complete: false`. Each record is explicitly
`metadata-only`, and each record retains a source identity. A reader may
therefore report the observed records and their source-scoped identity, but
must not turn absence from a page or snapshot into withdrawal, availability,
or material authorization.

The expected arrays provide a small cursor contract: the first two records are
the ordered page and `remaining` is the continuation set. The fixture's
`records` membership is intentionally not in that canonical order; raw JSON
array order is not pager evidence. `S2` also shows that the same logical name
can have a new revision/ABI (`C-r2`) while `B-r1` remains present. The observable
result is the exact IDs and revision/ABI selected by the fixture, plus raw
membership and source identities, not a version comparison or resolver decision.

The negative control changes only the top-level `S1` coverage to
`complete: true` while leaving its sources partial. That contradictory claim
must be rejected. A syntactically valid JSON view is not evidence of complete
coverage.

## Boundary and pending work

This draft does not establish native binary availability, package download,
installation, dependency resolution, HTTP/CLI parity, shard completeness, or
cross-provider global enumeration. The native/public CLI dependency is absent
from this source-scoped fixture, so an end-to-end CLI assertion remains
source-ready and explicitly pending. The named Python test is a stdlib
contract assertion only; it is not an execution result and must not be used to
mark a roadmap item complete.

When a real native reader/public executable is available, a pending integration
command must feed this fixture through that reader and assert its returned pager
order directly (including the `first`/`remaining` boundary). No such executable
is present in this source-scoped worktree, so no native command or runtime result
is claimed here; the stdlib test below intentionally does not manufacture order
evidence by sorting the fixture.
