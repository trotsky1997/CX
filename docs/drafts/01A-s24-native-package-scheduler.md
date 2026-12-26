# S24 — Native package action scheduler

Scope: actual selected-package DAG execution, one explicit independent native
app root (or supported test root), local authored native scalar object source
packages. The S23 resolver/graph proof is the authority on selected package
IDs and edges; the scheduler does not perform another dependency selection.
Explicit ordinary-native execution is ordinary, not Strict proof. The
default Native Strict path continues to refuse unproved cross-package bodies.
No registry package execution, speculative archive, package module merging,
incremental action cache or S25/S26 work.

The existing real ready.hpp dispatch_graph is reused, including its
validated provider relation, reverse topological critical-path priority
(distinct fanout, then stable input index), shared mutex/condition variable,
ABI-backed worker launcher and join. Its existing caller form remains
unchanged. The new package_schedule.hpp converts the exact S23 action graph
IDs and needs to scheduler indices, verifies provider-first prerequisite
records and exact selected-root closure, and appends the actual link action
depending on the root product. Its transitive closure ensures all selected
provider objects were successfully produced before linking. The action
adapter does not manufacture object or archive receipts.

Package scheduling is bounded to at most 4096 selected package products
and one link, 65536 distinct selected product prerequisites plus the link
prerequisite, and at most 256 effective worker callback loops. The actual
ABI job budget respects an explicit requested job limit and nested automatic
worker constraints. The observed count of worker-loop entries, not distinct
OS threads, and peak active action callbacks are reported separately. Link
and compilation execute only inside actual ready callbacks. New callbacks
stop immediately after a failure is observed under the scheduler mutex;
already running actions complete and the ABI launcher joins all workers
before reporting. No more downstream readiness is published after failure.
Transaction rollback/publication is the separate execution owner's boundary.

The optional current trace is schema cx-native-package-schedule/1. Every
actual action records id, kind, needs, status, readyUs/startUs/finishUs and
startOrdinal/finishOrdinal under the same scheduler mutex. Null means an
event did not occur; no guessed elapsed time for skipped actions. Ordinals
share one real monotonic event sequence; timestamps use actual monotonic
elapsed microseconds from dispatch start, not a clock baseline or claim
of exact CPU time. Counts plannedActions/dependencyEdges/requestedJobs/
effectiveJobs/workerLoops/peakActive/started/succeeded/failed/skipped/
readyPushes/readyPops/elapsedUs/failureObservedUs/failureOrdinal/
runtimeFailed describe actual dispatch. Graph preflight failures are not
invented action attempts. The failure report is retained even when an
actual callback throws after active tasks have been joined. Real physical
process overlap is measured independently by the workload audit, not
inferred solely from callback count.

The focused production scheduler unit checks selected-closure validation,
provider-before-consumer events, real two-callback rendezvous and failure
join, serial failure suppressing a ready independent action, null skipped
events and finite pre-dispatch guards. The rendezvous is a correctness unit,
not a sleep benchmark. Actual independent native package workload, real
internal link/run, failure/no stale output and measured process overlap will
be collected after the single normal shared CX build.

The focused actual unit was compiled/linked with configured g++-15 and the unchanged real libcxabi.a/libcxrt.a. Initial controlled compile exposed the C++23 JSON comparison overload for std::string and the live JSON value; the adapter now checks string type and extracts the actual selected ID explicitly. Initial compile 3.58 s rc1 retained; final actual unit passed all 12 checks (compile/link 4.66 s rc0), including real two-callback rendezvous, joined failure and no downstream admission. No producer TU was rebuilt for this unit.
