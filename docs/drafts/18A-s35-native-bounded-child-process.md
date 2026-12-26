# S35 Native local task child lifecycle

The concrete dependency-light public API in cx/system/process.hpp
is ordinary Native Linux x64, not the earlier generic hosted process
API or an implicit Strict-safe process capability. It invokes the
actual explicitly selected CXC system SDK provider. Compile and
internal link explicitly select that component; the public CX
source header is supplied with the existing explicit support
include root. The actual System runtime provider owns the pinned
directory, executable validation, process launch, inherited
descriptor setup, capture, deadline and wait operations. No external
command interpreter, PATH search, ambient environment, network
operation or Hosted fallback is used or supplied.

The caller provides a valid readable NUL-terminated directory and
single safe executable basename (at most 63 bytes), an optional one
bounded argument, explicit owned Environment of at most eight
63-byte key=value records and an owning ByteBuffer destination
of at most 64 bytes. The public wrapper additionally rejects
path traversal, separators, missing/oversized strings and unapproved
name characters before native execution. Argument bytes remain
literal; no shell interpretation occurs. Directory "." or a single
safe relative child directory only is admitted. The actual provider
validates a regular ELF at the pinned directory and executes the
actual selected file, not an unrelated PATH candidate.

ProcessResult records the actual stage, native failure return and
directory close return; successful wait reports an observed exit
code or signal and captured byte count. Nonzero exit is an actual
exit, not a spawn failure. stdout and stderr are merged as bounded
raw bytes, including zero. A failed call does not publish partial
output or replace the previous destination. The provider's fixed
2000 ms actual monotonic deadline and fixed capture limit report
actual negative error -110 (timeout) / -75 (overflow); on failure
the provider still terminates/reaps its own actual child. This is
a scoped single-child contract, not a process-tree termination,
sandbox, interactive terminal, arbitrary command, shell or network
service. The wrapper always closes a successfully opened pinned
directory after the provider call, including failure. The public
result exposes its actual return and refuses contradictory provider
counts without synthesizing an errno.

The actual process fixture builds independently authored Native
child and parent objects through the real selected compiler,
links both via the real internal linker, then traces the parent
and its deterministic task-local child calls. It asserts exact
binary merged capture and explicit environment, literal argument
metacharacters, optional argument, exit 42 and nonzero exit 7,
invalid leaf/overlong argument preflight, missing directory and
missing safe executable, overflow with unchanged output, genuine
timeout and later successful recovery. It tracks actual spawned
and reaped IDs, observed kill on deadline, pinned file execution,
actual successful parent FD opens/closes with no outstanding
observed descriptors, and no external shell/network operation.
Physical object/image extents, compile dependency inputs and
accepted genuine link reports are preserved; no fake elapsed or
compile counts. The current actual CXC runtime supports ordinary
pointer boundary semantics; no broader Strict claim is made.

Relevant primary runtime interfaces: Linux
[openat(2)](https://man7.org/linux/man-pages/man2/openat.2.html),
[execveat(2)](https://man7.org/linux/man-pages/man2/execveat.2.html),
[wait4(2)](https://man7.org/linux/man-pages/man2/wait4.2.html),
[pipe2(2)](https://man7.org/linux/man-pages/man2/pipe2.2.html),
and [clock_gettime(2)](https://man7.org/linux/man-pages/man2/clock_gettime.2.html).
Measured observations are appended only from actual producer/test
receipts.
