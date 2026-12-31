# S40 CP21 — actual frame-owned dispatch counters without generic atomic

Original changed cxrt crossed the unrelated ranges dependency and
genuinely refused at `src/runtime/cxrt.cpp:5:2 <atomic>`.
The actual dispatch implementation needs only two frame-owned U64
counters (next reservation and smallest failed index), relaxed/acquire
load, weak CAS relaxed/relaxed, and weak CAS release/relaxed.
The real new `src/runtime/dispatch_counter.hpp` implements exactly
these operations using the actual Native compiler's typed atomic
intrinsics at the original memory orders. It is an aligned noncopyable
and nonmovable owner initialized before workers; the actual existing
dispatch frame joins all workers before destruction. No generic
std::atomic facade, fallback, arbitrary memory order, queue or
general thread lifetime claim.

The two actual existing loops move to shared `try_claim` and
`record_failure` helpers: claim retries failed weak CAS with updated
expected, rejects at count without adding, and returns the reserved
index; the minimum loop retries only while the index is smaller than
the observed value, publishes with release, and consumers load acquire.
The original caller uses these very helpers and retains its worker
lifetime and convergence control. Valid next<=count is an actual
caller invariant, not an arbitrary corrupted-counter recovery policy.

The independent fixture is sequential because no actual concurrent
thread facility is selected for this gate. It checks 258 successful
claims (256 regular plus two near maximum), three refused exhausted
claims and preserved output, 256 decreasing failure publications,
512 nonreplacing equal/greater requests, two explicit weak-CAS mismatch
expected updates and two bounded successful CAS retries. It observes
the exact Native object's actual 64-bit locked CMPXCHG instructions
with read-only disassembly and rejects external atomic symbol calls;
compiler typed/dependency facts and Native internal link proof accompany
the actual executable. Target exit42 only after all actual predicates,
no allocation; copy and broader Strict failclosed controls preserve
the prior ordinary artifact/dependencies. Memory-order arguments
are fixed at the production intrinsic call sites, with the genuine
current lowerer's atomic order behavior; **no multithread test or
blanket release/acquire proof is claimed**. No new SDK component,
producer or parser build. CP21/G1 only.

## Actual current first gate (CP21)

The genuine current matching `installed-g1-cp20-exception-boundary-runtime`
compiler passed **5/5** first in **7.077465790 s**. Actual accepted
ordinary dependency/typed receipt includes the real shared production
dispatch_counter.hpp: 11,608 bytes, five identities and eight probes,
zero generic atomic header inputs. Actual ELF object 4,568 B,
internal executable 4,096 B, two objects and 43 relocations.

The physical object contains **two distinct actual 64-bit LOCK CMPXCHG**
instructions, one in `DispatchCounter::compare_exchange_weak_relaxed`
and one in `DispatchCounter::compare_exchange_weak_release`. Exact
bytes `f0 48 0f b1 17`, `lock cmpxchg %rdx,(%rdi)`; each loads
expected into RAX and stores the resulting RAX through RSI
(`48 89 06`), with condition result `sete`. ELF symbol inspection
found no unresolved external atomic helper. This is genuine x86-64
atomic emission and real sequential expected-update behavior,
not separate proof of concurrent scheduling/release-acquire behavior.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 1.947401616 s |
| Internal Native link | rc0 | 2.999559550 s |
| Native target | rc42 | 0.013044096 s |
| Copy owner refusal | rc1, copy.cpp:2:81 use of a deleted function | 0.612579372 s |
| Broader Strict refusal | rc1, dispatch_counter.hpp:12:1 CXN0001 unsupported class declaration outside checked fixed scalar-field object scope, later direct source loop also outside proved trip scope | 1.160414398 s |

Actual real target checks: 258 successful claims, three exhausted
refusals preserving output, 256 strictly smaller minimum publications,
512 equal/greater no-replacement requests, two explicit CAS mismatch
expected updates, two success checks. No target allocation and no
multithread test. Both negative compiles preserved prior ordinary
object and dependencies. Three compiler calls, one internal link,
one real target, 3,423,255 trace bytes, no external IP or foreign
compile/target process. Separate read-only object/symbol inspectors
record actual physical bytes; no external compiler/linker.
Raw `/evidence/S40/receipts/dispatch-counter-direct/` and
`/evidence/S40/dispatch-counter-direct.{log,time}`.
One original cxrt required-source retry remains independent; no
producer rebuild or full Native Strict bootstrap claim.

### Actual changed required cxrt source frontier

The one actual original changed cxrt probe used the same genuine
matching CP20 installed compiler and exact canonical native source
action. It crossed the atomic dependency and genuinely refused at
`src/runtime/cxrt.cpp:6:2 <bit>`: compiler rc1,
1.398429080 s actual, 1.495640521 s outer. No object/link/target
was produced. Exact original trace and diagnostic record
`/evidence/S40/receipts/cxrt-selected-dispatch-counter-frontier/`.
This advances the real original source dependency frontier, but
does not establish any successful self-bootstrap generation.
