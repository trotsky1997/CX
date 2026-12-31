# S40 CP31 — fixed scalar dispatch job budget

Status: isolated source/test/instrumentation draft, no actual result
yet. Previous CP30 original required cxrt crossed std::fscanf and
refused at real std::max with undeclared name, line37:19..21,
actual3.049680104 s, no object/link/target. The original has only
seven scalar min/max sites, not a generic algorithm workload. The
selected runtime need not invent a standard algorithm facade.

Real production internal dispatch_budget.hpp uses fixed uint64_t
by-value comparison and nonzero floor. Each operand is evaluated
exactly once; the initial real unsigned hardware query is widened
once, preserving old max(1u,value), no second query. Other original
Win/Hosted affinity min sites keep exact numeric comparison in
their existing explicit maintenance branches; no new Windows
claim. The actual automatic_jobs policy now calls the same shared
pure function: only positive quota and period compute
1+(quota-1)/period, which is representable even at U64_MAX. Divide
memory by the existing 896 MiB allowance, take minimum of
processors, memory slots and32, floor1. Exact existing explicit
request try_cast remains; min of count and converted budget, or
count and automatic measurement, uses the real fixed comparison.
No duplicate resource measurement, no signed narrowing or unsafe
ceil addition. The original nested serial/zero policy is factored
as a pure helper with actual bool TLS state passed once by the
existing production dispatch_execution wrapper. No concurrent
worker algorithm, lease, or callback change. Remove obsolete
<algorithm> include from actual cxrt source; do not add std min/max,
initializer-list or entire algorithm facade.

New true Native shared source fixture tests ten min/floor cases
(including ties, full unsigned width and hardware-width value),
two one-evaluation predicates counting exactly three actual
operand calls, 21 automatic budget cases (zero quota/period,
memory limits and32 cap, positive ceiling, U64_MAX boundary),
ten serial/nested/zero-count cases including refused unchanged
out value. No artificial resource allocation, device query or
worker launch. One actual fixture compile, real internal link,
actual target42. Driver reads physical dependencies/ELF, checks
no std min/max or worker/resource provider imports and actual
only target exec and exit (zero measured resource/worker/I/O
syscalls). Records actual time and work, no fake CPU speedup
or perf baseline. Existing real worker and RAM provider tests
not repeated. This direct source gate exercises actual shared
pure functions, not a copied algorithm or full original source;
the exact canonical original required cxrt probe follows
once current gate passes. No new general Strict proof or
full selfhost generation claim.

## Actual CP31 shared scalar gate

Matching actual current CP29 installed Native compiler, first
actual3/3 PASS outer1.995128929 s, raw
`/evidence/S40/receipts/native-dispatch-budget-direct`.
Actual compile .926126531 s, object6856 B, actual dependency
51595 B/28 identities/131 probes including exact production
dispatch_budget.hpp. Actual object had no standard min/max or
worker/resource provider relocation. Internal link .874988519 s,
accepted validated image8192 B, two input/runtime objects,
79 relocations, 26 archive members decoded and zero selected.
Actual target42 .021831426 s completed ten min/floor predicates,
two one-evaluation assertions with exactly three operand calls,
21 automatic budget cases and ten serial/nested/zero cases: 43
actual bounded predicates. Actual trace only the target execve
and exit_group, zero resource/worker/I/O operations; no heap
or hardware measurement or duplicate worker run. Exact trace
bytes1070 compile,939 link,279 target (2288 total). This is
real shared scalar-policy execution and complete requested
unit scope, not full original Strict product proof.

## Actual original required source after scalar budget

Same current matching CP29 Native SDK, actual required original
cxrt action in C++29 Strict freestanding Native Linux, raw
`/evidence/S40/receipts/cxrt-selected-dispatch-budget-frontier`.
Actual compile4.076530398 s, outer4.196918401 s, rc1, complete64
Strict diagnostic findings, omitted0. First true
dispatch_error.hpp:7:1 class declaration outside checked fixed
scalar-field object scope, then genuine selected array.hpp:17:19
and additional type/ownership/semantic coverage refusals.
The previous std::max undeclared-name source blocker has crossed
into actual whole-source Strict semantics, not a successful object.
One actual Native compile, no object/link/target. No general
class/lifetime/Strict proof or full selfbootstrap claim; preserve
the actual findings for focused next scope.
