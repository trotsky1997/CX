# S40 — original cxrt Native affinity dependency reduction

Status: isolated next-checkpoint source change. No new compilation
or runtime result yet. CP28's actual original required cxrt source
reached the real <sched.h> preprocessing blocker at line13:2;
actual compile2.741640185s / outer2.912532347s, no object/link/target.
See exact selected production frame and original frontier evidence
in 18A-s40-dispatch-production.md.

The original Linux measure did two processor queries: initial
dispatch_hardware_concurrency() and later sched_getaffinity +
CPU_COUNT. After CP28, the selected Native initial provider
cxcrt_hardware_concurrency is already the real Linux x64
sched_getaffinity query, counts actual returned mask bytes, refuses
invalid failed/oversized return as zero, and the existing
std::max(1u, ...) supplies conservative lower bound. The actual
new installed worker production fixture already physically
recorded one affinity query and accepted real result. No fake
sched.h/cpu_set_t/CPU_COUNT facade. In the selected Native profile
only, remove the duplicate query and its include dependency.
Explicit Hosted maintenance retains the original sched_getaffinity,
CPU_COUNT and min behavior; Windows branch untouched and not
claimed verified. Existing physical RAM calculation and cgroup
limits remain unchanged. This is no new SDK or broad POSIX scope.

Test/instrumentation is the actual canonical original cxrt source
required action using matching selected Native compiler, same
manifest/C++29 Strict flags and current source; do not rerun the
already actual CP28 provider or worker frame just to reproduce one
query. The actual prior selected worker runtime receipt
dispatch-production-selected-run (actual hardware query1, real
target42) is the physical producer prerequisite. The new canonical
gate records exact actual first subsequent diagnostic or accepted
object and actual compiler/link/target counts. If the next genuine
<unistd.h>/sysconf dependency remains, preserve the actual
frontier and separately implement real native physical RAM
semantics; no claim that this source-only removal crosses all
resource dependencies. No speculative future SDK or runtime
benchmark, no full Strict/selfhost claim.

## Actual CP29 changed original source gate

Same genuine matching installed CP28 Native SDK and one changed
original cxrt source action, exact actual
`/evidence/S40/receipts/cxrt-selected-native-affinity-frontier`.
Compile3.057653679 s, outer3.160474784 s, actual rc1, one complete
preprocess include-not-found now at cxrt.cpp:16:2, real <unistd.h>.
One actual Native compiler invocation, no object, link, or target.
No worker producer or earlier run repeated. The source-only
affinity dependency reduction crossed <sched.h> to actual
remaining <unistd.h>/sysconf; physical RAM/cgroup behavior
unchanged and not yet executable in original whole-source
Native Strict path. No full product or selfhost acceptance.
