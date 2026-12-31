# S40 CP23 — canonical Native frame-owned joinable workers (pending)

The real original cxrt after the platform bit dependency change
stops at `src/runtime/cxrt.cpp:8:2 <thread>`. The actual code uses
only hardware_concurrency and a frame-owned vector of jthreads
whose callable ignores a stop token, catches foreign callback
exceptions and retains its counters and context until all workers
join. A launch/allocation exception stops further worker creation;
the current caller and existing workers can finish, never retrying
already claimed indices. The existing broad SDK std::thread/jthread
headers require generic tuple/invoke/stop APIs and terminate on
the thread constructor's launch failure, not this actual policy.
Do not substitute a fake thread facade.

The original genuine SDK threads.cpp had already compiled on an old
Native candidate (actual rc0, ELF 5,568 B, raw
`/evidence/S40/receipts/native-worker-source/`), but no runtime link or
target was accepted. It referenced TLS allocation/stack bounds,
cleanup, allocator and EH state. The old standalone Linux TLS auxv
initialization was not the selected Native internal linker startup;
its layout was never initialized by it. The previous internal linker
emitted global BSS Course EH state and a global thread destructor head.
Calling the existing worker body concurrently before those
prerequisites are coherent would not be a safe or truthful proof.

## Coordinated canonical contract

One genuine Linux x86-64 Variant-II TLS template and distance, actual
linker boundaries `__cppgm_tls_template_start/end`,
`__cppgm_tls_block_start/thread_pointer` and absolute alignment
`__cppgm_tls_template_alignment`. The actual shared
`cx/native_thread_control_abi.hpp` defines 32-byte, align16
Control {self, owned storage, floor, ceiling}. Both initial and worker
TLS use the exact same layout; initial storage is null, worker storage
is its actual allocator-returned base. Worker validates real address
ordering, image extent, alignment/distance and size before allocation,
zeroes the actual TLS memory extent, copies only actual template bytes,
constructs the typed Control, sets real stack bounds. No auxv dual
layout or compatibility facade. The retired Linux standalone
startup/old frame table provider paths explicitly reject, while
non-Linux source branches remain unchanged; no Windows test claimed.

The genuine existing Linux joinable clone source is narrowed to the
real selected owner path. Native clone sets the shared VM, TLS and
child-clear-tid with a separate guarded stack. A child returns from its
callback frame before invoking the actual generated
`__cppgm_finish_thread` to drain real per-thread TLS teardown and
verify EH invariants; only then marks finished and exits its own
thread. Join waits for real cleared TID before checking finished and
reclaiming owned TLS and guarded stack. Failed launch reclaims
already-created resources and returns no handle. Failed join leaves
ownership in place. No selected detach or alternate serialized
worker implementation. The actual Linux semantics for child clear
and futex wake, shared VM and separate stacks follow
[Linux clone(2)](https://man7.org/linux/man-pages/man2/clone.2.html).
The source-level motivation is real constructor/run synchronization,
resource failure and join-on-destruction in
[C++ draft thread.jthread.cons](https://eel.is/c++draft/thread.jthread.cons);
this narrow project-owned API does not claim the general standard
thread/stop contract.

CX frame group `src/runtime/dispatch_workers.hpp` acquires a real
join-record allocation before successful launch can create an owned
handle, uses actual placement construction, releases a failed attempt
without changing the accepted owner list, and joins each handle
before releasing its bookkeeping. A failed join cannot let the
borrowed callable frame escape (destructor traps rather than abandon
live storage). No arbitrary thread type, no copy/detach and no
independent host allocator/compile/link. The original production
cxrt caller will only migrate to this shared group after actual provider
link and execution acceptance. Current pending code is not a
completed/released prerequisite.

## Separate actual gates

`tests/cx_s40_dispatch_workers_cli.py --phase link` compiles the
actual changed threads.cpp and tls_storage.cpp provider, plus the
two distinct real witnesses, with the matching actual compiler and
strictly selected freestanding SDK. It retains dependency and
structured diagnostic receipts, symbol and relocation inspection
(actual join/launch/TLS exports, generated finish marker, absolute
alignment boundary, no Linux detach export), and actual internal
Native link facts including canonical TLS extent +32-byte control.
Copy and broader Strict refusals preserve the ordinary witness
artifact. A source/link failure records the exact first actual
blocker, no target executed. Successful link admission is not
permission to claim concurrent execution or run an unproven TLS/EH state.

Only after the actual per-thread EH, allocator and teardown
closure is verified and execution authorized, `--phase run` consumes
the exact previously admitted binaries without compilation or
substitution. Distinct actual worker paths:

* Overlap/TLS: three real child TIDs start and cannot leave before a
  real atomic barrier opens after every worker entered. Their private
  TLS template initial values and thread pointers differ from the
  changed parent value. 96 disjoint actual reservations, minimum
  failure publication, join-all and stable parent thread locality.
* EH/teardown: three real worker try frames overlap with a parent
  frame; a second barrier holds all actual catch frames live together,
  exact distinct caught values and independent TLS values. Actual
  registered TLS cleanup records must run before join, and the
  parent's own EH and TLS state remains correct.

The observer checks actual Linux clone thread/TLS/child-clear flags,
three distinct child IDs, actual child-only exits, real guard
protections, worker TLS mappings and stack reclamation (no host
worker execution/IP connection). It records actual per-PID traces
and stack/TLS cleanup; no invented concurrency based on elapsed
timing or a serial witness. The explicit source barriers have bounded
parent wait and open both gates before join on a failed attempt.
Real provider/linker completeness and measured actual gates pending.
CP23 source is excluded from unrelated independently completed work
until this exact prerequisite is proved. S40 Native Strict self-bootstrap
still has no successful full generations.

## CP24 coherent candidate actual link-only admission

Root authorized one isolated matching CP24 link-only gate, not
execution. It genuinely passed in **6.971176746 s** outer on
`installed-g1-cp24-thread-state-clock-runtime`, using the actual
canonical shared ABI header and pending exact SDK provider sources.
The admission receipt is `linked-not-executed`: targetExecuted=false,
concurrentExecutionProved=false. No thread was started; no
allocator concurrency, exception interleaving, guard, lifetime,
teardown behavior or general pointer proof is inferred from link.

| Actual action | Result | Elapsed |
|---|---|---:|
| SDK threads source | rc0, object 4,104 B; 15,425 dependency bytes, 8 identities, 48 probes | 0.648074948 s |
| SDK TLS source | rc0, object 2,960 B; 9,380 dependency bytes, 8 identities, 48 probes | 0.474568275 s |
| Actual overlap witness | rc0, object 8,520 B; 18,398 dependency bytes, 12 identities, 63 probes | 0.691120036 s |
| Actual EH witness | rc0, object 12,192 B; 18,641 dependency bytes, 12 identities, 63 probes | 0.656590977 s |
| Native overlap internal link | rc0, ELF 16,520 B, 7 objects/241 relocations | 0.989697139 s |
| Native EH internal link | rc0, ELF 16,520 B, 7 objects/335 relocations | 1.686385762 s |
| Copy owner refusal | rc1, copy_refusal.cpp:2:78 use of a deleted function | 0.330359503 s |
| Broader Strict refusal | rc1, native_exception_base.hpp:6:1 CXN0001 unsupported fixed scalar-field class scope | 0.882586628 s |

Actually emitted SDK worker relocations name the original Native clone
and child entry/complete plus `__cppgm_finish_thread`, in that
order (child entry at 0x624, finish 0x629, complete 0x632).
The SDK TLS object's actual relocations name all four template/block
bounds and the canonical absolute alignment boundary (actual x64
PC32 relocation at 0x28). Read-only physical ELF inspection shows
both accepted targets have PT_TLS at 0x404000, file bytes 8,
memory bytes 112, alignment 16; genuine selected linker proof
reports actual 144-byte TLS block (memory112 + 32-byte TCB).
This proves link admission and the real physical layout only—not
working TLS identity or allocator behavior. Both negative controls
retained the prior ordinary witness bytes.

Eight real CXC invocations (six compilation requests including the
two refusals, two internal links), 37,292 trace bytes, no target or
foreign executable and no external IP. Exact raw
`/evidence/S40/receipts/dispatch-workers-cp24-link-only/`; actual
isolated source `work/cp24-worker-link-only/{cxc-source,source}`.
These linked artifacts are **not authorized for execution**.
The later per-handle process-exit lifecycle and actual mapped
allocator/guard gates require a new coherent matching provider/link
admission before any true overlap/EH target. Canonical production
cxrt remains unmodified, worker source remains pending and excluded
from independently verified checkpoint releases.

## CP25 pending stable per-handle process-lifecycle ABI

The CP24 accepted link-only snapshot above remains immutable and
is never executed. This separate isolated source uses only the new
shared `cx/native_worker_lease_abi.hpp` contract: align8 eight-byte
`cx::native::thread_abi::WorkerLease { unsigned long long state; }`,
initial state zero, actual generated
`int __cppgm_worker_reserve(WorkerLease*) noexcept` and
`void __cppgm_worker_release(WorkerLease*) noexcept`. Reservation
establishes one live token and increments actual active ownership;
a duplicate/null/sealed/capacity refusal is not a live new lease.
Release consumes the stable live token exactly once, and duplicate
release terminates even while another lease is active. No old
no-argument counter or generic compatibility path.

The selected worker allocates and placement-constructs the real
stable Worker bookkeeping record first, with its lease field at a
single address. It reserves before child stack/TLS allocation,
publication or clone. Reservation failure frees the owner record
without release. Actual launch failure reclaims any created
stack/TLS, releases its live token, and destroys/deallocates the
record. The owning joiner alone releases after real child-clear-tid,
completion, and actual stack/TLS reclaim, before final record
destruction/deallocation. No child releases; no Linux detach.
The CX group owns only the actual handle+record, never copies
or calls release on the provider token, and refuses to abandon a
failed join.

The later actual worker gate requires the per-handle lease header
as a real dependency and emitted reserve/release relocations, and
marks its accepted link-only receipt with the stable-token ABI.
Old CP24 linked binaries cannot be selected by the new run phase.
The overlap witness additionally attempts invalid null start/join
while real accepted worker owners are active; the accepted owner
count remains unchanged, then all workers release their gates and
join. The coherent process's successful exit must occur only
after all owned leases have been consumed. The separately owned
actual lifecycle gate verifies two stable leases A and B, duplicate
reserve refusal, release A and duplicate release A while B is
still live (expected actual terminate134). Its raw actual receipt
will establish that invariant once; do not duplicate it here or
dereference a freed Worker handle to manufacture a negative.
This is a pending exact current source/fixture update only, not
actual validated lifecycle or execution evidence. Await the
coherent matching compiler and independent real lifecycle/allocator/
EH closure, then new single current link-only and separately
authorized actual overlap/EH run. No canonical worker merge,
temporary old link repeat, broad std::thread or claim of concurrency
until that actual proof.

### CP26 current-link/run instrumentation preparation (isolated only)

The exact new shared stable-token header is physically copied from
the canonical lane1 CP26 ABI. The earlier CP24 link-only binaries
remain historical and cannot satisfy new admission. Before the new
run, use the actual CP26 guard/lifecycle and allocator receipts, not
a guessed runtime capability. Itanium C++ ABI §3.3.2
([one-time construction](https://itanium-cxx-abi.github.io/cxx-abi/abi.html#once-ctor))
requires initialization ownership to persist until release or abort;
publication must not admit other threads before construction completes.
The distinct lane1 guard and A/B lease controls establish their
actual bounded runtime behavior; this test does not duplicate them.
Linux [clone(2)](https://man7.org/linux/man-pages/man2/clone.2.html)
requires separate stack storage for shared-address-space execution,
and child-clear-tid notification is a kernel action, not just a
callback return. This worker gate checks actual thread exit plus
owned stack/TLS map reclaim afterward.

The source workload now distinguishes entry-slot reservation from
worker readiness. Each of three real owners finishes TLS setup and
publishes readiness before the parent opens the first gate. Each
then makes one distinct nonempty work claim and reaches a second
gate before any drains the remaining 96 shared items; successful
exit requires every worker's count positive, the complete hit
domain, the exact total and cursor, and the actual min failure
18. Both gates are released on failure before join. The EH barrier
likewise waits for successful TLS teardown registration before
allowing throws; each active catch is held until the others arrive.
No sleep or sequential fallback. This adds no generic threading or
memory-model proof beyond the actual checked ordinary runtime.

The run observer records actual parent and child PID traces,
normalizes strace split/resumed lines, matches each kernel clone
stack pointer and TLS address to its own actual parent mappings,
verifies all six reclamations occur after that matching child's
thread-only exit, and measures the common live interval from the
last clone completion to the first exit. It retains actual syscall
counts, all successful mmap/munmap requested extents and exact
additional map/unmap pairs including worker-thread allocations,
and lists unmatched actual mmap extents at process exit without
claiming those are either necessarily leaks or necessarily owned
worker allocations. Reported throughput is 96 actual accepted
claims / actual trace-inclusive target wall time; no untraced or
speedup claim, no dummy workload or invented comparison baseline.
No results or timing have been measured for this pending current
fixture. Need matching new link-only admission after real guard,
stable lease, allocator and EH/teardown closure, and separate
explicit execution authorization. The existing CP24 historical
admission remains no target execution.

### Actual CP26 matching link-only admission

The exact current isolated stable-token source and updated fixtures
were compiled and linked once with the matching coherent CP26
`installed-g1-cp26-guard-lease-output-rss-runtime/bin/cxc`.
The actual first admission passed, outer 7.523 s. The first shell
launcher observed that /usr/bin/time was not installed before
Python or CXC could execute; its separate launcher-before streams
are retained. Shell timer measured the one actual gate. Raw:
`/evidence/S40/receipts/dispatch-workers-cp26-link-only`,
and sibling stdout/stderr/time.

| Genuine action | Actual elapsed s | Actual object bytes | Actual dependencies bytes / identities / probes |
|---|---:|---:|---|
| Worker provider | 1.439472234 | 4352 | 16543 / 9 / 49 |
| TLS provider | .609520998 | 2960 | 9380 / 8 / 48 |
| Overlap fixture | 1.073596193 | 9472 | 19520 / 12 / 63 |
| EH fixture | .635553041 | 12432 | 18917 / 12 / 63 |
| Overlap internal link | .994815461 | — | — |
| EH internal link | .973410624 | — | — |
| Copy refusal | .321004731 | preserved | preserved |
| Strict refusal | .847525677 | preserved | preserved |

Both real internal links validated inputs and physical images.
Each had seven input/runtime objects, ten offered archives, 23
decoded archive members and two selected. Overlap image 16520 B,
273 checked/applied relocations, 68 TLS relocations, 11 generated
thread state symbols, 2 EH and 1 RTTI members; EH image 20616 B,
359 checked/applied relocations, 135 TLS relocations, 11 generated
thread state symbols, 2 EH and 2 RTTI members. Both actual
`runtimeMappedAllocation`, `runtimeWorkerLease` and
`runtimeThreadStateTls` were true. Physical PT_TLS: overlap
0x404000 and EH 0x405000, both 8 file bytes, 112 memory bytes,
alignment16 and generated block144 including exact 32 B control.
The provider's actual PLT32 relocation at 0x3ab is reserve,
0x3fa and 0x4b8 release (launch rollback and owning join);
child entry0x664, generated finish0x669, and completion0x672
form the actual linked ordering. TLS provider real PC32 relocations
include template start/end, block start, thread pointer, and
absolute alignment at 0x28. Exact stable lease header is in
accepted provider dependency receipt. Copy refusal actual
copy_refusal.cpp:2:78 deleted function; Strict actual first
native_exception_base.hpp:6:1 CXN0001 unsupported class outside
checked scalar-field scope, previously accepted object and
dependency bytes unchanged. Eight actual CXC invocations,
37484 trace bytes, no external compiler/linker/network/target
execution. Admission `linked-not-executed`, stable-token-v1.

Separate prerequisite observations, not counted as worker results:
CP24 thread state layout actual single-thread target42, 4/192
file/memory bytes, block224, 20 state symbols, 165 TLS relocations;
CP25 mapped allocation actual target42, maps32/48/48/32/96/48,
one resize48→8224, all owned released; CP26 stable lease lifecycle
actual target42 plus duplicate release, underflow, unowned, active
exit, and unsealed drain each134; four48B successful mappings
and releases, no owned residue. CP26 guard retained actual
same-thread target42 and reentrant/unowned-release/invalid-state
each134, 4 wakes/0 waits/8 gettid. Whole compile lifetime facts
remain incomplete and Native Strict lifetime unsupported; no
actual contended guard closure, no general concurrent EH
or allocation claim. These prerequisite receipts are
`native-thread-state-layout`, `native-mapped-allocation`,
`native-worker-lease-lifecycle-resumed`, and
`native-static-guard-resumed` respectively under the same actual
evidence root. The latest admission therefore proves only real
object/dependency/ELF/link closure; no worker has run, no canonical
worker merge and no aggregate bootstrap claim. Separate root
decision required for physical execution.

### CP26 actual isolated concurrent execution (separate authorization)

After the matching link-only admission and actual scoped
prerequisites, the separately authorized run used precisely the two
accepted executable files from that current CP26 admission. No
compiler, relink, source change, older executable, or canonical
worker integration was part of execution. The exact four input
object symbol/relocation listings contained no static guard
acquire/release/abort reference. The exercised source has constant
initialized private TLS and automatic ownership, not a contended
local static initialization. This preserves the earlier guard
proof limitation. The actual tracer help confirmed --kill-on-exit;
the run only used that containment with a hard subprocess timeout
of 30 s. No timeout occurred; all actual threads and parent
processes exited normally. Failure would have been rejected and
retained rather than retried.

First actual run passed both target42 results, wall .426 s, with
zero new compilation and zero new linking. Raw actual
`/evidence/S40/receipts/dispatch-workers-cp26-run`, sibling
stdout/stderr/time. There was precisely one target exec in each
trace group, no external execution or network use. Both groups
had exactly three real successful clone calls and their distinct
worker TIDs with actual CLONE_THREAD/SETTLS/PARENT_SETTID/
CHILD_CLEARTID. Each actual worker stack pointer and TLS address was
matched to its unique owned parent mmap, then physically reclaimed
after that child's thread-only exit(0).

| Actual measurement | Overlap claims | Concurrent EH |
|---|---:|---:|
| Traced target wall s | .134369329 | .084503771 |
| Common live interval (kernel trace) ms | 18.941 | 22.027 |
| Clone calls / thread exits | 3 / 3 | 3 / 3 |
| Guarded stacks reclaimed / requested bytes | 3 / 6303744 | 3 / 6303744 |
| Worker TLS mapping reclaimed / requested bytes | 3 / 549 | 3 / 549 |
| Other exact map/unmap pairs / requested bytes | 6 / 450 | 13 / 978 |
| Total actual mmap/munmap calls | 12 / 12 | 19 / 19 |
| Total requested mmap/munmap bytes | 6304743 / 6304743 | 6305271 / 6305271 |
| Unpaired mappings at process exit | 0 | 0 |
| gettid / sched_yield / futex | 7 / 22 / 1 | 7 / 25 / 1 |
| mprotect / arch_prctl / exit_group | 3 / 1 / 1 | 3 / 1 / 1 |
| Actual trace bytes | 4874 | 6081 |

Overlap parent PID98779, worker98780/98781/98782; EH parent98786,
worker98787/98788/98789. Physical common live interval is last
successful clone completion to first actual worker exit (not a
claim of simultaneous CPU instruction execution). All 96 real
distinct claimed work items and each worker's initial contribution,
exact minimum failure18, private initial TLS17/unique changed
values and distinct addresses, parent99 and real ownership cleanup
were required by the actual returned42. This corresponds to
714.448756 trace-inclusive claims/s for this one complete bounded
run, including launch/join and tracing, not a speedup or
untraced benchmark claim. EH returned42 only after three live
catch frames with distinct expected values, each registered actual
runtime TLS teardown callback observed its own value, successful
real join of all owners, and the parent's own try/catch and TLS99
preserved. All six workers across the two bounded cases actually
exited and the parent reclaimed each corresponding mapping. The
stable live owner release preceded successful process exit;
the independent A/B lease refusal receipt remains separately
scoped and was not repeated here.

These results are actual ordinary Native Linux x64 worker,
TLS/EH, join and bounded frame-claim execution on the isolated
provider/group. No generic std::thread API, no contended local
static guard proof, no complete lifetime analysis, no complete
Native Strict approval, no Windows result, no full CX/CXC
self-host generation, and no canonical integration claim. Further
production application to original cxrt and selected SDK packaging
requires separate root scope and its own real current gate.
