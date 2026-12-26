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

Actual final local queue/readiness and trace gate pending.

Reproduce:
    python3 tests/s36_native_event_loop_cli.py --cxc ACTUAL_INSTALLED_NETWORK_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
