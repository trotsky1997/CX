# S36 Native bounded task-owned loopback stream

The concrete public cx/net/native_loopback.hpp API is ordinary Native
Linux x64. Its selected CXC network component is the actual
provider of socket, listener, connect/accept, poll, bounded
partial send/recv, half-close and close. The public path does not
accept an external address or caller-selected destination port:
LoopbackListener opens an actual ephemeral IPv4 127.0.0.1 endpoint,
returns the observed kernel-assigned port for local metadata, and
connects only via that same live listener handle. No resolver,
external network operation, scanning, host networking fallback,
shell, TLS or general Strict proof is supplied. The current API
serves the explicit task-owned local service only, not a sandbox
for arbitrary hostile code.

Listener and stream own their actual descriptors exclusively,
are noncopyable, permit ownership transfer, and close the resource
once (including scope destruction). Explicit close is idempotent
and exposes actual provider failure rather than retrying a potentially
reused Linux descriptor. Listener/stream connection and acceptance
reject an already-owned destination before opening a new handle.
Failed actions do not publish a new owned handle.

The stream accepts owning bounded ByteBuffer values, with at most
64 raw bytes. Each nonempty write or read first waits for the
requested actual readiness and makes at most one nonblocking
transfer; the result reports actual transferred bytes, readiness,
wait/I-O/close calls and actual signed provider error. Send of a
fully consumed source is a zero-work success. The caller advances
its offset by actual positive progress; receive replaces the
destination only on a genuine positive count. Timeout, cancellation,
would-block, EOF and error do not overwrite prior destination
content. A zero-duration readiness request with no ready bits is
would-block; a positive elapsed wait with zero bits is timeout.
The current maximum wait is 2000 ms per request, and the explicit
preexisting cancellation flag goes to the actual provider
(return -125). This is not a general cancellation of an already
blocked external operation; readiness bound and partial I/O
results are explicit. Unexpected contradictory provider results
are refused without inventing an OS error. Write half-close
uses actual shutdown and preserves read-side ownership, allows
the peer's EOF, prevents further writes, and leaves full close
explicit or scope-owned.

The actual focused Native fixture uses a single task-authored
program and one real local listener, moves listener and stream
ownership, exercises invalid/duplicate opens and invalid wait/offset
without kernel use, an actual finite accept timeout, no-data
nonblocking and timed waits, actual cancellation, a seven-byte
binary request with a zero byte and bounded three-byte receives,
four-byte reply after half-close, two actual peer EOF observations,
explicit close and destructor cleanup. It asserts only observed
transfer counts and actual result properties, and contains no
host socket or synthetic transport. The observer traces actual
CXC compilation and internal link plus the real target; it
checks the physical selected network-header dependency and
actual ELF/link proof, the kernel-assigned loopback destination
of the same listener, partial byte counts, actual poll timeouts,
half-close, successful descriptor creation/close balance, and
no external exec or destination. Independent event queue and
HTTP layers use the same actual local boundary.

See Linux primary interface descriptions:
[socket(2)](https://man7.org/linux/man-pages/man2/socket.2.html),
[bind(2)](https://man7.org/linux/man-pages/man2/bind.2.html),
[getsockname(2)](https://man7.org/linux/man-pages/man2/getsockname.2.html),
[connect(2)](https://man7.org/linux/man-pages/man2/connect.2.html),
[accept(2)](https://man7.org/linux/man-pages/man2/accept.2.html),
[poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html),
[send(2)](https://man7.org/linux/man-pages/man2/send.2.html),
[recv(2)](https://man7.org/linux/man-pages/man2/recv.2.html),
[shutdown(2)](https://man7.org/linux/man-pages/man2/shutdown.2.html)
and [close(2)](https://man7.org/linux/man-pages/man2/close.2.html).
Actual runtime receipts and measured action work are appended only
after the actual product executes.

The first actual compile and internal link completed. The target
transferred all 11 expected bytes, observed the first true
recvfrom zero and the second write shutdown, but returned 31 at
the second EOF assertion. The exact trace showed a genuine
POLLIN|POLLHUP on the fully half-closed client followed by
getpeername returning ENOTCONN; the provider declined the receive
before a real recvfrom was attempted. All three actual sockets
were still closed by ownership cleanup. This is a provider
terminal-stream validation defect, not a weaker EOF expectation
or imaginary completion. The original failure receipt is retained.
The current requirement is a genuine terminal receive on a proven
local stream, not treating ENOTCONN itself as synthesized EOF or
weakening connection/send validation. The public fixture and
its two actual EOF assertions are unchanged.

## Actual corrected Native stream receipt

The CXC owner corrected the terminal receive path only: the
provider retains the actual identity of its own peer-verified
connected socket, matches the still-current local socket in
the terminal ENOTCONN case, observes real readiness/hangup and
performs a scratch MSG_PEEK receive. The actual corrected trace
on the same public source contains
recvfrom(..., 1, MSG_PEEK|MSG_DONTWAIT, NULL, NULL) = 0.
No bytes were read from an unknown peer or synthesized; send
and connection validation remained unchanged. The corrected
runtime archive was 9086 bytes. The prior failed execution was
preserved rather than counted as a pass.

The first actual corrected stream gate passed rc0 in 0.506151917 s;
its recorded inner observation was 0.425517982 s. Exactly one
actual Native ordinary compile (148.114627 ms) and one actual
internal link (97.679902 ms) were traced. Target execution took
140.292269 ms and returned 42. The actual object was 27416 bytes
with accepted complete/cacheable dependency facts, 24985 input
bytes, 7 physical input identities and 8 probes, including the
actual selected SDK network header and public loopback source
header. The validated internal link reported 3 objects, 2
archives, 3 decoded members and 1 actual selected network member
(zero selected minimal archive members), 328 relocations, 50
sections and 75 symbols, with a 20480-byte executable, accepted
and validated inputs/image.

Actual socket observations: two socket calls, one kernel-selected
127.0.0.1 bind, one connect to that same assigned port (56177 in
this receipt, no fixed or external destination input), and one
accepted socket. All three observed descriptors were closed,
zero remaining. The actual send counts were 7 and 4 bytes; actual
receive counts 3,3,1,0,3,1,0 bytes, hence 11 bytes in each direction
aggregate and two true EOF receive observations (one terminal peek).
The receive capacity prevented any receive larger than 3 bytes.
Three actual poll timeouts and two write half-closes were observed.
The explicit cancellation test returned the real provider cancellation
status without transfer; no extraneous socket was created. The
unchanged public fixture also verified invalid-input and ownership
refusal, moved-from/idempotent handles and scope cleanup. All
observations refer to the actual local task target and selected
Native runtime, not an external service or a synthetic transport.
No benchmark comparison or unrelated rerun is claimed.

### Terminal final SDK receipt

A final isolated provider refinement replaced the first corrected
scratch-peek terminal path with the actual identity-bound terminal
nonblocking receive, conserving legitimate pending bytes rather than
assuming a terminal stream has no readable payload. The exact final
trace after the second half-close observes ENOTCONN, verifies local
socket and readiness/hangup, and performs the real
recvfrom(..., 3, MSG_DONTWAIT, NULL, NULL) = 0. Both EOFs are therefore
genuine actual receives on the terminal final product, not an inferred
status. The unchanged public fixture passed again using the final
9134-byte selected network archive (8856-byte member, 818-byte
header). The earlier scratch-peek receipt above remains separately
identified, as does the first actual failure.

Terminal final gate rc0 in 0.456389655 s; its recorded inner
observation was 0.378481719 s. One actual Native compile took
146.846253 ms, one internal link 99.901040 ms, and the target
100.259343 ms with return42. Object 27416 bytes and dependency
facts (24985 input bytes, 7 identities, 8 probes) remained actual.
The validated 20480-byte executable had 3 objects, 328 relocations,
50 sections, 75 symbols, 13208 actual text bytes and actual entry
address 4207520. One decoded actual selected network member,
zero selected minimal runtime archive members. Observed two
socket calls, 3 opened/closed sockets with zero remaining,
one bind/connect to the same actual ephemeral local port (42807
on this run), one accept; send [7,4], receive [3,3,1,0,3,1,0],
11 bytes sent/received, two actual EOFs, three poll timeouts and
two half-closes. No new product CX source or changed fixture was
needed, and these separate actual measurements are not a
controlled timing comparison.
