# S40 CP34: private catalog source detail naming

The actual coherent CX maintenance build on CP34 stopped after 88.403778742 s
with one PCH, 63 CXX actions, two link actions and one regeneration reported
in the wave. Raw first failure:
`/evidence/S40/cx-s40-cp34-local-maintenance.log`.
The two compiler errors were `src/catalog.cpp:459:22` and
`src/catalog.cpp:560:24`: reference to detail is ambiguous. The anonymous
namespace's private source-record function detail collides with the genuine
cx::detail namespace introduced by the owned JSON HEX header.

Rename exactly its definition, three recursive calls (vcpkg revision and Xmake
version normalization), and two actual external-to-anonymous-namespace calls
to catalog_source_detail. No lookup, source read, version handling, JSON
projection, error behavior, signature, namespace, public API, or output change.
The coherent maintenance resume actually passed 458 CXX actions and three
links in 455.228741450 s, with no PCH or configure repeat, yielding a
56820504-byte actual producer. First failure and old 56745656-byte producer
are retained.

The separate attempted local product control used the obsolete top-level
`info` command, which is intentionally retired: actual rc106, 0.135413735 s,
unknown command, no handler reached and zero connections. Raw
`/evidence/S40/receipts/cp34-catalog-source-detail-local`. This does not prove
the renamed helper's runtime behavior. The previous suggested
tests/upstream_catalog.py is a Python tool test, not a CX product CLI witness.
Use retained real local registry_contract.py mirror and task-owned consumer
with the canonical `cx pkg info` route (no compatibility alias). The narrow
three-provider test uses explicit requested versions, exercises vcpkg revision
and Xmake v-prefix recursion plus BCR source detail, asserts exact normalized
identity/version/provenance, and records actual connection/work observations.
No external network or recipe execution is requested. The separate registry
index binding caller is unchanged by exact rename and not claimed executed by
these three controls. Actual canonical local product controls passed all three. No full Native
self-bootstrap claim.

## Actual canonical local product results

Raw `/evidence/S40/receipts/cp34-catalog-source-detail-canonical` retains
actual argv, stdout, stderr, trace and observation rows. All three commands
returned 0 and passed exact source detail, normalized identity and local snapshot
provenance; all recorded zero connect calls. Actual measurements:

- vcpkg: `1.2.3#2`, 0.447364703 s, 2344 stdout bytes.
- bcr: `1.2.3`, 0.251431418 s, 1837 stdout bytes.
- xmake: `v1.2.3`, 0.267570840 s, 1527 stdout bytes.

No compiler, linker or external network action in these three product queries.
The earlier retired-command refusal remains separate, not a catalog behavior
failure. The existing measured coherent maintenance compile/link is not a Native
Strict self-bootstrap generation.
