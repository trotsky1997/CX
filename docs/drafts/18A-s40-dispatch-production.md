# S40 — selected Native production CX dispatch frame (next checkpoint draft)

Status: isolated source, test and instrumentation prepared; not yet
merged, built, installed or executed. The separate CP26 isolated
provider and group have genuine link/run proof in
`18A-s40-dispatch-workers.md` (two actual target42, all six real
workers joined, no unmatched actual mmap). This checkpoint proposes
selected SDK publication and application of those exact mechanisms
to the original required cxrt source, not a full Strict/selfhost
claim.

## Exact current production dependency and profile

Original `src/runtime/cxrt.cpp` needed <thread> at line8 for
`std::thread::hardware_concurrency()` and its vector of jthreads.
Actual original canonical Native probe had explicit --backend=native
and -ffreestanding. The CXC actual PredefinedText implementation
supplies __CPPGM__, __STDC_HOSTED__=0 for that profile and concrete
Linux x64 __linux__/__x86_64__. Select the native worker route only
when all four compile-time conditions hold. Require the selected
physical <cx/native_worker.hpp>; no header-availability probing,
generic std::thread façade, or host fallback. An explicit conflicting
Hosted maintenance macro is a preprocessing error. The current
CMake maintenance seed target alone gets CXRT_HOSTED_MAINTENANCE=1;
that route also requires __STDC_HOSTED__=1 and retains the separate
existing host std::thread/jthread implementation. Unknown profiles
refuse; no new host, Windows, or other-target runtime support is
claimed.

The production adapter narrow changes are CMakeLists.txt (explicit
maintenance define only), src/runtime/cxrt.cpp (actual CPU query,
serial/nested budget check and execution call), the internal
dispatch_worker_profile.hpp, dispatch_execution.hpp and exact
previously proven dispatch_workers.hpp. The two worker launch
routes exist only at explicit compile-time boundaries; a failed
Native allocation/worker launch does not select the maintenance
route. The borrowed DispatchFrame's immutable count/action/context
and two already-real atomic counters outlive all accepted worker
ownership. The original callback loop and typed DispatchResult are
retained: exact claim, successful callback continues, nonzero or
caught exception records the minimum failed index and stops that
participant. Caller performs actual work, too. Null nonempty
action is still rejected before the original jobs() call, no
partially run batch retried. A Native launch refusal creates no
unowned child; existing workers and caller finish the same batch.
The group consumes actual unique handles with successful real join
or traps rather than returning through a borrowed frame. Constinit
thread-local running state is saved/restored on all callback exits;
the original jobs() nested automatic case returns1, explicit
positive requests remain allowed. Both real worker paths and actual
caller execute the one shared original callback implementation.

The selected package must be a combined-only freestanding-worker
component of the matching actual freestanding-runtime. Two real
provider members derived solely from CP26-proven threads.cpp and
tls_storage.cpp; exact selected physical public file only
cx/native_worker.hpp, archive libcxrt-worker.a. The SDK owner
validates exact exported/imported symbols/relocations and real
member selection, including actual lease and linker TLS boundary;
not generic TLS/COMDAT allowance or old object reuse. Private ABI
headers remain canonical source used for provider build only.
The older separate Linux startup/unwind routes are explicitly not
the selected runtime; generated internal Native linker startup,
per-thread finish, stable owner lease, and mapped allocator are
the real existing implementation. Existing non-Linux source
branches are not validated here.

## New actual gate, after matching selected package

tests/fixtures/s40-dispatch-production/frame.cpp directly invokes
the exact shared production frame implementation and serial/nested
budget helper, not a separately copied fake dispatch operation.
Original cxrt's complete source still needs its real remaining
platform query dependencies; canonical original source probe is a
distinct gate after selected package. The shared fixture runs:

- real hardware count through selected provider, zero-count frame
  with null callback, exact serial budget0/1 behavior;
- 96 disjoint actual accepted work claims with two real join-owned
  extra workers plus caller. The first three callbacks hold a
  bounded no-sleep barrier so all participate. Twelve nested
  caller-only operations on the respective owners prove the shared
  nested budget check and restore of active TLS. Worker initial
  private TLS and parent original state distinguished;
- separate concurrent failed frame with three actual first callback
  claims held by the same bounded barrier, one actual thrown int
  caught by the production catch-all, minimum failure index0.
  Real participant identities must be distinct and the caller
  participates once. No post-join frame use or detached thread.
  Physical resource pressure is not injected or claimed exercised.

tests/cx_s40_dispatch_production_cli.py has separate link and run
phases. Compile exactly once with real selected physical worker
header (not CXC source overlay), actual CX source dependencies,
no <thread>/<vector> header and no static-guard relocations.
The actual selected archive must decode/select both members and
the actual internal linker reports accepted validated image with
thread state, mapped allocator and stable lease true. The distinct
explicit mixed-profile negative must fail and preserve the prior
accepted object and dependency bytes. No repeated historical
Strict/ownership negatives. The run requires actual new matching
admission, not CP26 isolated executables. Tracer kills all tracees
on tracer termination and hard30s run timeout; failure raw retained,
no automatic rerun. Successful complete source predicates and
actual target42 required. At most two simultaneous extra workers in
each of two sequential frame batches, four actual clones total.
The tracer tracks each actual stack/TLS live map to exact child
exit and parent unmap, physical common live intervals, one real
hardware affinity query, full syscall counts, exact mapping byte
pairs and no residual owned mapping. Throughput is the actual
96 accepted claims / whole traced target wall time (including
nested/failure work and tracing), no baseline/optimization claim.
No actual numerical result exists for this unrun draft.

Canonical original source after selected installation gets the one
real previously required cxrt probe with exact plan flags; preserve
the first subsequent actual diagnostic if whole-source Strict still
cannot compile. No general contended guard, complete lifetime,
Strict concurrency/full source or S40-generation claim. No S41.

## CP28 actual selected package link-only gate

Actual matching installed `installed-g1-cp28-worker-value-identity-runtime`
accepted the fresh production frame, outer 2.941539655 s, all
three actual commands passed their expected outcomes. Raw
`/evidence/S40/receipts/dispatch-production-selected-link`.
Compile 1.225721234 s, object19752 B, 64604 actual dependency bytes,
35 identities, 188 probes. The actual public selected SDK header
822 B was physically read; no <thread> or <vector> dependency.
Internal link .880733405 s, seven actual objects, 11 offered
archives, 25 decoded and four selected archive members: worker
2/2, base runtime1, stdio1, every other component selected0.
Selected worker archive7920 B, two real members7312 B aggregate.
Physical executable20616 B, 353 checked/applied relocations,
107 TLS relocations, 11 generated thread-state symbols, two EH
members, and accepted validated inputs/image. Actual link
mapped-allocation, stable-worker-lease and per-thread-state flags
all true. Physical PT_TLS 0x405000, file4, memory112, align16,
actual block144 includes the 32-byte control. Production frame
actual PLT32 imports are launch, join, hardware query, thread
identity, yield, actual throw and begin/end catch. Physical
selected worker archive actual reserve0x3ab, rollback/join
release0x3fa/0x4b8; child callback0x664 then generated finish0x669
then completion0x672. TLS member actual alignment PC32 0x28.
Mixed-profile actual refusal .581193322 s, source
dispatch_worker_profile.hpp:8:2, conflicting Native/Hosted profile;
prior accepted object and dependency receipts retained unchanged.
Three actual native invocations, 14808 trace bytes. No target
was executed in this gate.

Read-only pre-run physical source/ELF evidence: production frame
and all actual offered members of the three selected archives
(base, stdio, worker) have zero cxa_guard acquire/release/abort
relocations. The embedded worker runtime is the exact real
clear-TID join/finish/stable lease provider previously proved in
the separately scoped CP26 gate. No unproved contended static
guard is invoked by this fixture. The two bounded sequential
batches are each up to two extra real workers and one caller;
first3 callbacks bounded to one million yield polls, no sleep.
The fixture invokes only local borrowed callbacks, real hardware
affinity query, actual thread/TLS/mapped memory operations; no
external network, host process/device or fallback. Native group
waits for clear-TID, verifies completion, reclaims then consumes
lease; on failure no detach or return through a borrowed frame.
Provider join/worker gate conditions themselves are not an absolute
runtime deadline: the separate runner bounds actual target
execution to30s using strace kill-on-exit and refuses failures
without repetition. This matching selected fresh link is
`linked-not-executed`; separate root-authorized actual run is
required. No contended guard/complete lifetime/Strict/selfhost
claim.

## CP28 actual selected production frame execution

Separately authorized, the exact newly admitted installed worker
archive production frame image ran once, not a CP26 executable and
not a new compile/link. Both the real callback success and
failure batches completed; actual target42 at .110258379 s,
whole gate .243 s. Raw
`/evidence/S40/receipts/dispatch-production-selected-run` and
sibling stdout/stderr/time. Actual one target exec, PID101836,
distinct actual worker TIDs101837/101838 then101839/101840.
Two separate batches, two extra actual workers at a time and
caller; physical common live intervals 21.747 ms and 7.804 ms
from last clone completion to first worker exit. The second
batch starts only after first worker exits. All actual four
thread-only exits0 and parent exited42; no timeout or failure.

Production shared frame checks required all 96 actual unique
successful claims, twelve nested caller-only claims on the
respective actual owners, worker-local initial TLS17 versus
parent99, restoration of callback-active state, and three
distinct simultaneous failing callbacks (one actual thrown int
caught by the production catch-all), minimum failed index0.
Hardware query was a real single sched_getaffinity call. Physical
trace 6778 B: four clone, four guard mprotect, one arch_prctl,
23 gettid,16 sched_yield,2 futex,4 exit,1 exit_group. Exactly
17 successful mmap/munmap pairs requesting 8,406,420 B in
each direction. Eight uniquely owned worker stack/TLS pairs
requested 8,405,724 B in each direction, matched to actual
corresponding child exits prior to parent reclaim; nine other
exact pairs696 B. No unmatched mapping. The throughput arithmetic
870.682127478 trace-inclusive successful claims/s uses total
target wall including startup/join, nested and failure work
and tracing, not a performance speedup or independent untraced
benchmark. No external executable, network, fake worker,
ambient thread header or hidden Hosted fallback.

This is actual selected Linux x64 ordinary Native frame execution
with the real production shared callback and worker provider;
not full original cxrt compilation, no actual resource-pressure
injection, no contended guard proof, no complete lifetime
analysis, no Native Strict concurrent approval, no full CX/CXC
selfhost generation, no other-target claim. Original required
cxrt source must receive its distinct actual canonical scoped
probe to identify the next remaining whole-source blocker.

### Actual original required cxrt frontier after worker selection

The one canonical current required source action
tu/cxrt/src/runtime/cxrt.cpp used the exact matching CP28 installed
CXC, C++29 Strict Native Linux, freestanding-runtime selection,
existing manifest defines, and actual original source (not the
extracted fixture). Raw actual
`/evidence/S40/receipts/cxrt-selected-production-worker-frontier`.
Actual compile 2.741640185 s, outer 2.912532347 s, rc1, one complete
preprocess include-not-found at cxrt.cpp:13:2, now real <sched.h>
rather than previous <thread>. One actual Native compile,
zero object, no link or target, no full product acceptance. The
actual production selected frame success above therefore crosses
the original worker dependency but does not prove original cxrt
or full selfhost. The next real dependency is Linux resource
measurement, still outside the completed worker gate.
