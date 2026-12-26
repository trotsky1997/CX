# S23 selected dependency lock graph

Only current offline package and action graph resolution is covered. CX
records the actual selected node IDs from its resolver, not inferred
edges from configuration text; package requests are not treated as
selected releases. Current lock entries have schema 2 (container format 1,
resolver revision 2), deliberately not a compatibility shim. Each package
row records ordered unique dependency, development, tool and private-edge
lists. The validator requires actual package identity, nonempty version,
correct host/target role, registry selected-version agreement, existing
endpoints, a private subset of ordinary dependencies, no orphan package,
and no directed cycle. It walks the selected graph iteratively with
bounded package/key/byte/edge input; no newly implemented compiler,
scheduler, index lookup, network, or hash verification.

The plan retains the actual selected lock snapshot and request key.
Missing required context is "locked"; malformed selected schema/graph is
"lock"; an otherwise well-formed lock with changed actual manifest,
configuration, or selected edge is "locked" after comparing the
successful actual resolver closure. The write path verifies the selected
snapshot has not changed between resolution and publication, validates
each new scoped graph and preserves actual unrelated selections. It
writes atomically through the existing writer, and does not rewrite
identical selections. Scoped member/production views retain only their
own reachable graph and clear excluded development edges. Package-only
graph receipts do not claim a native executable or compiler proof.

The direct lock unit tests actual JSON shape and controlled graph
validation. The independent actual CLI test
tests/s23_lock_graph_transaction_cli.py uses a temporary app -> middle ->
leaf graph, creates a genuine offline lock, verifies same request reuse,
mutates only its own lock and manifest, compares exact retained bytes,
and refreshes a true changed version. Actual results are pending the
single shared S23 CX build. Existing source-lock inspection's schema
reader was migrated to the new format without implementing future bundle
or scheduler behavior. Reference: Cargo lock/resolver documentation
https://doc.rust-lang.org/cargo/reference/resolver.html and machine-readable
resolved graph https://doc.rust-lang.org/cargo/commands/cargo-metadata.html .
