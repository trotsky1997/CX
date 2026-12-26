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
