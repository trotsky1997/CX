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
and refreshes a true changed version. The single shared S23 CX build and final actual checks completed. Existing source-lock inspection's schema
reader was migrated to the new format without implementing future bundle
or scheduler behavior. Reference: Cargo lock/resolver documentation
https://doc.rust-lang.org/cargo/reference/resolver.html and machine-readable
resolved graph https://doc.rust-lang.org/cargo/commands/cargo-metadata.html .


## Measured acceptance

The actual direct lock unit compiled and exited zero: 30 shape, identity,
binding and selected-edge checks passed; compile 4.332946763 s and run
4.328286 ms. The independent public CLI performed 18 actual observations
(7 accepted operations and 11 controlled refusals): initial missing
context; generated package-only graph; locked plan; unchanged lock and
sync; old schema, missing endpoint, duplicate edge, cycle, unreachable
package, invalid private subset, target-as-tool; valid but stale edge and
version; changed real leaf manifest; explicit refresh; locked plan and
unchanged refresh. All 18 observations passed with exact expected
structured diagnostic code and prior lock bytes retained on every
refusal; stable operations preserved the lock, and no object was emitted.
Initial actual runner elapsed 0.465966193 s. After the final shared
resolver/action correction, the same independent runner exited zero in
0.437764481 s. These are observed elapsed times, not a speed baseline or
a claim of compilation/scheduler performance.
