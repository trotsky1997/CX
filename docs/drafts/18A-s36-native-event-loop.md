# S36 Native bounded single-thread event owner

Canonical optional `<cx/async.hpp>` exposes the current actual
`<cx/system/event_loop.hpp>` implementation. This is not a general
coroutine executor or concurrent scheduler. It uses actual S32
ByteBuffer owning payloads, S36 selected Native local loopback
stream readiness ABI, and its actual fixed eight-slot metadata
`EventIndexStorage=int[8]` in `cx/system/event_storage.hpp`.
No ambient external destination, arbitrary callback, background
thread, unbounded allocation, or host runtime fallback.

EventLoop is noncopyable/nonmovable; it owns up to eight slots, with
checked logical capacity0..8 when empty. Insertion/removal/cancel
perform O(1) linked-list/free-list metadata updates and exact
bounded logical byte copies. Full/stopped/invalid-ticket refusal
does not replace a preceding ticket/payload or trigger a wait.
EventDelivery owns its copied bytes; subsequent slot reuse or
queue destruction cannot mutate it. The caller supplies a scalar
work budget, decremented only on actual successful dispatch;
empty/budget exhaustion/stopped leave output and budget unchanged.

EventTicket is a move-only cancellation capability with nonwrapping
process-lifetime queue identity and per-slot generation. Its
valid() means a credential is present, not that its event is still
pending. Foreign credentials are not consumed; stale credentials
reject and clear without touching the current slot; successful
cancel removes the one actual event and clears its ticket. Reset
discards the credential without implicit cancellation; no pointer
to a destroyed/reused queue. Exhausted identity/slot generation
refuses reuse rather than wrapping. The owner identity counter
and queue are single-thread only. Stop permanently prevents new
events, removes all pending slots by bounded work, and never
dispatches canceled payloads.

wait_and_post uses the actual caller-owned local LoopbackStream
wait API: queue preflight precedes any readiness wait, so stopped,
full or used-ticket cases preserve the caller's native result and
do not poll. A real nonzero ready mask becomes an owning one-byte
queued event with the caller's kind. Timeout/would-block,
explicit pre-cancel (provider refuses without a poll), and native
failure publish no event. No persistent socket borrow or claim of
interrupting an already-running poll from another thread.
Cumulative saturating work counts actual post attempts, accepted/
refused operations, cancellation and dispatches, linked insert/
removals, payload bytes copied both directions, peak pending, and
actual readiness ABI invocations and results. Readiness ABI calls
are distinct from OS poll syscalls (explicit cancellation never
waits).

Actual ordinary Native selected network component executes this
source; no arbitrary dynamic queue/OS external body Strict proof.
Linux [poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html)
documents zero timeout and readiness event semantics; the admitted
runtime uses only the bounded local loopback interface and actual
native return values. No network destination or shell in this
queue implementation.

The focused actual unit checks cap0/full, moved ticket and wrong
owner, middle cancellation/reuse, stale generation after reuse,
budget/empty/stopped refusal, owning saved delivery and owner
lifetime identity without a borrowed pointer. It checks the
cumulative queue work from the actual operations. A separate real
local listener/client/accepted stream drives one idle timeout,
pre-cancel, real one-byte write/read, actual readable mask dispatch
and backpressure before waiting. The actual trace checks local
endpoint/timeout/byte-transfer effects, not synthetic socket
readiness. Source consumption explicitly uses current task-owned CX
headers plus actual installed selected network component; no fake
installed Core profile.

## Actual final Native event-loop acceptance

First actual shared final SDK gate rc0, dedicated wslc strace:
inner0.40129239300040354 s and outer0.479805119 s. Actual selected
[core, network] component, installed network.h extent818 B and
loopback archive7046 B/one member. Inspect manifest882 B/
path probes35/driver header64 B/networkHeaderFiles1/headerBytes0
and no optional system/Core/module material reads. Actual compile
dependency receipt complete/cacheable true, ten inputs/identities,
39295 B and probeAttempts12, exact current authored source and
actual selected installed network header.

Genuine ordinary Native Course object37136 B, internal link
ET_EXEC20480 B/entry4210192, objects3/relocations379, runtime
requests3/hits1/built2/EH1/RTTI0; actual selected network archive
decoded1/selected1. Actual target returned42. The executable
validates the queue work counters from actual operations:
post_attempts11/posted7/backpressure2/invalid_tickets3/
cancelled3/dispatched4/budget_refusals1/empty_steps1/
stopped_refusals2/queue_steps14/payload_bytes25/peak_pending3,
waits0/unsaturated; foreign owner separately refuses, and a
credential surviving destruction never aliases a later queue.
The actual target also checks middle cancel/reuse, stale active
slot generation, FIFO, owned saved delivery after source/slot
change, budget and stop preservation.

The second actual queue checks post_attempts5/posted2/
backpressure1/cancelled1/dispatched1/queue_steps4/
payload_bytes3/peak_pending1, actual readiness ABI waits3,
ready_posts1/timeouts1/pre_canceled1/wait_errors0/unsaturated.
The target validates the actual native canceled -125 with no ready
mask, full preflight leaving native result intact, genuine ready
mask1 and actual received byte42. These are predicates evaluated
by the actual target, not a synthetic per-event reporting stream.

The full genuine syscall trace observed socket2/bind1/listen1/
connect1/accept4 1/poll5/ppoll0/sendto1/recvfrom1/close3,
one actual byte sent and received. Bind and connect address
127.0.0.1 only; kernel selected the ephemeral listener port.
Actual nonblocking connect completed on writable poll; one
readable zero-timeout poll returned0, then one writable and two
readable polls returned1 around that byte transfer. No poll with
the distinctive full/pre-cancel requested timeout, no second
timeout or external destination, no other process executed.
Pre-cancel is a real ABI refusal before OS poll, not asynchronous
interruption of a concurrent wait.

Actual trace totals one SDK inspect, one Native compile, one
internal link, one target42; traced 55.009/171.236/106.397/
50.465 ms respectively. No duplicate run, source compiler/linker
fallback, shell or generic/parallel Strict proof. These measured
workflow facts are not a comparative benchmark.

## Final corrected selected network archive acceptance

The runtime lane corrected its genuine EOF/readiness edge handling
after the initial measured pass. The same unchanged event-loop
source/fixture was re-executed once by the shared gate against the
fresh final selected installed network archive. Actual rc0,
outer0.628378244 s/inner0.5109683659993607 s. Initial pass above
is retained as historical evidence, not substituted for final.

Final actual selection core/network, header818 B unchanged,
archive9086 B/one member (actual corrected provider object8808 B
in shared producer evidence), inspect manifest882 B/path probes35,
networkHeaderFiles1/headerBytes0. Same ten physical dependency
inputs/39295 B/probeAttempts12, complete/cacheable true. Actual
consumer object37136 B and final ET_EXEC24576 B/entry4211360,
objects3/relocations396, runtime requests3/hits1/built2/EH1/RTTI0,
selected network archive decoded1/selected1. The final real
target returned42 with the same authored queue/readiness work
predicates. Real syscall trace remains socket2/bind1/listen1/
connect1/accept4 1/poll5/ppoll0/sendto1/recvfrom1/close3,
one actual byte each, loopback endpoints only, one real idle
timeout, no extra poll for full/pre-canceled path. Actual final
trace totals one SDK query, one Native compile, one internal
link and one target execution, traced 102.595/220.495/117.483/
51.861 ms respectively. No stale artifact or external fallback.
No separate extra test or production build from this lane.

## Terminal final selected runtime acceptance

After the runtime lane's terminal correction, the shared gate
again executed the unchanged event-loop source and fixture once
against the exact terminal installed archive. Final actual rc0,
outer0.486667606 s/inner0.39764263500001107 s. Actual network
header818 B, terminal archive9134 B/one member (shared producer
object8856 B). Same measured source dependency inputs10/39295 B/
probeAttempts12, complete/cacheable true; actual consumer object
37136 B and ET_EXEC24576 B/entry4211408, objects3/relocations396,
runtime requests3/hits1/built2/EH1/RTTI0, actual terminal network
archive decoded1/selected1. Actual syscall counts unchanged:
socket2/bind1/listen1/connect1/accept4 1/poll5/ppoll0/sendto1/
recvfrom1/close3, one byte sent and received, loopback only.
Same executed queue/readiness predicates and target42. Trace
one SDK query, one Native compile, one internal link, one target,
traced 55.835/188.897/104.233/33.218 ms respectively. This
terminal result is the final selected artifact evidence; both
earlier real passes above remain historical measurements.
No additional own-lane run/build.

Reproduce:
    python3 tests/s36_native_event_loop_cli.py --cxc ACTUAL_INSTALLED_NETWORK_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
