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
not a sleep benchmark. Actual independent native package workload, real internal link/run,
failure/no stale output and measured process overlap are recorded below.

The focused actual unit was compiled/linked with configured g++-15 and the unchanged real libcxabi.a/libcxrt.a. Initial controlled compile exposed the C++23 JSON comparison overload for std::string and the live JSON value; the adapter now checks string type and extracts the actual selected ID explicitly. Initial compile 3.58 s rc1 retained; final actual unit passed all 12 checks (compile/link 4.66 s rc0), including real two-callback rendezvous, joined failure and no downstream admission. No producer TU was rebuilt for this unit.


## Final actual joint execution

The one normal S24 production build completed 12/12 actions (11 TUs plus
link) in 41.722538104 seconds, link 12.544 seconds, retaining the actual PCH.
The unchanged released S21 Native SDK was used, no CXC rebuild. All four
final actual gates passed: transaction 0.403205869 s; package DAG 1.370808638 s;
independent user Native DAG 4.493131495 s; physical process audit
3.220348234 s. The initial fixture-only mismatches were a physical E8 count
and named archive expectation (current execution uses actual separate
objects); corrected observer expectations only, no additional CX build.

The representative 11-product native graph had 12 planned actions and
13 unique prerequisite edges including the final link. Actual requested
and effective jobs 2, worker loops 2 and peak active callbacks 2.
Actual started/succeeded/ready pushes/ready pops all 12; no failed/skipped
actions, no runtime failure, failure event null. Dispatch elapsed
583777 us. The actual final prerequisite product/app finished at ordinal
22 and 334574 us; link/app started at ordinal 23 (334716 us) and finished
at ordinal 24 (582789 us). Each selected provider ended before its
consumer began. Independent per-PID WSL audit measured actual peak two
concurrent compiler children, never above the budget, with 217.207 ms of
overlap during a 321.594 ms compiler span (sum child time 495.115 ms).
Eleven real CXC compile children produced 121048 object bytes; the one
actual Native internal link consumed the 11 objects plus actual runtime,
12 total, with 790 applied relocations and a 28672-byte executable.
The actual linked executable returned 42. No external compiler/linker,
network or guessed archive artifact.

The actual undeclared-name failure leaf00_unit.cpp:1:49 occurred at
scheduler ordinal 7 / 110334 us after four product callbacks had started.
The observed peak and worker-loop count remained 2; ready pushes 6 and
pops 4, started 4/succeeded 3/failed 1/skipped 8. The already-active
product/leaf02 (start ordinal 6) completed at ordinal 8 / 121763 us.
All eight skipped actions had null start/finish; two previously ready
leaf actions retained honest ready time 0, while downstream/link actions
had null readiness. Dispatch returned after the active callback finished
at 121802 us. Actual process trace four CXC compiles, peak two, real
overlap 80.230 ms, zero linker/target processes. No new admission after
failure ordinal 7; previous complete generation remained intact. The
default Strict request separately refused before any compile, link or
target process (two actual SDK/version queries retained), not an ordinary
fallback.

Restoration used a distinct complete generation: actual same 12 actions/
13 edges, ready/started/succeeded 12, peak 2, dispatch 592451 us.
The app product finished ordinal 22; actual link started ordinal 23
and finished ordinal 24. Physical compiler peak two and overlap
218.159 ms of a 316.363 ms compiler span; the actual linked executable
again returned 42. The independent audit contained 4 actual CX
invocations, 26 real CXC compiles, 8 real queries, 2 internal links and
2 target invocations with no IP connect. These are measured observations
under audit, not a controlled throughput comparison or claim of
incremental cache reuse. The actual 12/12 ABI scheduler unit retained
its real two-callback failure/join evidence.
