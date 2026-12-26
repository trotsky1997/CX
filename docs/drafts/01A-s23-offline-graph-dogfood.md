# S23 real local offline dependency graph and package-only lock (draft)

A genuine task-owned local C++26 workspace has a selected app,
two workspace members left/right, a shared local source package core
at authored version 1.3.0, a dev-only checks member and two unrelated
workspace apps, tool and unrelated, which must not enter
the selected closure. Left contributes a caret ^1.2.0 dependency on
the same core source, right contributes an exact 1.3.0 private
dependency. The actual local resolver selects one core node with both
incoming declarations. App has both ordinary members; --dev explicitly admits checks without
conflating contexts. The first actual attempt with an authored
[build-dependencies] tool declaration was correctly rejected: a native
source set cannot also declare module generators. The valid fixture
therefore keeps tool unselected; a legal module-package host-role graph
is a separate producer test.
The task-owned empty native index is a real offline source boundary
for the missing-release negative, not a fabricated accepted package
or digest.

Actual canonical CX project plan/lock/pkg tree/pkg why/sync commands
are invoked explicitly offline. The current package-level action graph
contains real resolved package identities, versions, authored
constraints, selected dependency roles, unique direct prerequisites
and a genuine provider-first order. The production closure contains
four nodes and four dependency edges; the dev closure independently
adds one checks node/edge. The two actual paths app/left/core and app/right/core
must be reported by why, without duplicating the provider action.
Verify real resolver work counters and observed graph work rather
than inventing a scheduler result.

The actual graph lock route writes package-only contexts, not a
compiler or build proof. Independently read actual lock schema 2,
root, version, package identity and adjacency for production and
dev selections: role-specific dependency/private/dev edges,
true local source identities, no host tools, and no unrelated package.
Preserve the actual lock bytes under --locked plan, tree and sync.
No digest computation or source hash verification is added.

Controlled local edits test actual missing lock, conflicting exact pin
while caret range still allows the local version, a concrete dependency
cycle, unknown workspace member, missing release in the real empty
offline native index, stale selected package declaration, and a
malformed edge in the previously genuine accepted lock. A blocked
resolve cannot claim an accepted package-action graph. Changed
lock/source bytes remain as submitted, not silently rewritten;
restore the original source or genuine lock and re-resolve the
same selection to the same exact action graph. Audit actual
process execution and Internet connection attempts: there must
be no compilation, link, external package fetch or target execution
in this package-only workflow; no executable/object/archive output
is produced or reused. The independent fixture intentionally does
not run the dependent application, because general multi-package
execution/scheduling is later S24. Local Native CXC proof continues
from prior stages but no compiler or build proof is asserted here.

Pure local unit tests check observed graph identity/topology/version
and process/connection refusal guards without treating constructed
metadata as actual compiler or resolver output. Actual workflow
retains per-step monotonic elapsed time and real resolver/graph work,
not an isolated baseline or a performance claim.

Actual final shared CX independent fixture exited 0. The real production
selection had four gathered and visited nodes, four dependency edges,
four action nodes, four action edges and four topology checks. The dev
selection had five of each, including checks. Configuration requests
and reuses were 8/4 and 10/5 respectively; both selections gathered
and visited the diamond's shared core once, reused it once in each
traversal, checked both authored version constraints, and used one solve
call with depth three. Candidate checks, backtracks, constraint copies,
index reads, mounts and mount reuses were all zero on these local
selections. Actual cold resolver receipt times were 18,152,757 ns
(production) and 18,125,684 ns (dev), not a comparative benchmark.

The genuine package-only lock held independent request contexts
linux-x64/app/-/default/native-strict and
linux-x64/app/-/default/native-strict/dev. Locked plans and tree
reported the same resolved graph, why returned both app/left/core and
app/right/core, and sync preserved the actual lock bytes. No host
tool or unrelated member entered either selected graph.

Seven real refusals were observed: missing lock (locked), exact pin
conflict right requires core 1.3.0 while local source supplies 1.4.0
(version), left -> core -> left (cycle), missing workspace alias
absent (member), missing-release with one empty-index read and zero
candidates (blocked, zero graph/action nodes/edges), stale package
configuration (locked), and app -> nonexistent in the prior lock
(lock). The six changed same-path controls restored the genuine
selected graph after restoring the submitted source/lock. No rejected
operation rewrote the original lock, produced output, or accepted a
stale graph.

Actual process audit counted 22 CX invocations, zero compiles, zero
native links, zero target runs and zero Internet connection attempts.
The whole observed workflow took 2.34627552801976 seconds internally
and 2.428784325 seconds externally. Pure graph/trace units passed 2/2.
No package execution/scheduling claim is made.

Reproduce:
    python3 tests/s23_offline_graph_unit.py
    python3 tests/s23_offline_graph_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary version model reference: https://semver.org/spec/v2.0.0.html
The current scope uses CX's existing exact and caret x.y.z contract,
not unrestricted SemVer extensions or future registry transports.
