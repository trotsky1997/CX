# S40 CP30 — actual counted cgroup v2 limit reader

Status: real shared source, unit/physical instrumentation and draft
prepared. Not yet compiled/executed. CP29 installed actual physical
RAM query passed, but exact original required cxrt action reached
semantic undeclared std::fscanf at line41:43, one complete
diagnostic, actual18.193720578 s concurrent wave, no object.
The selected real stdio already has fread/ferror/feof/fclose/fopen,
not scanf. Reuse these exact providers without a generic variadic
scanf implementation or fabricated limit.

The Linux kernel's [cgroup v2 controller interface](https://docs.kernel.org/admin-guide/cgroup-v2.html)
defines the memory.current usage, memory.max hard limit/unlimited
marker, and cpu.max pair (quota and period, unlimited marker for
quota). The existing original cxrt source only queries its three
literal v2 root/controller paths; preserve these exactly. No
new hierarchy discovery, v1 protocol support or guessed fallback;
unavailable v1/v2 controllers leave the earlier policy unchanged.
No setting or mutation of cgroups. The selected Native system RAM
and affinity providers and explicit Hosted maintenance boundary
remain untouched.

Shared internal cgroup_limits.hpp is used by actual original
cxrt.cpp and the genuine task-local test, not a separately copied
algorithm. One source-owned fixed64-byte packet, one counted
fread(size1,count64) per opened file, require actual EOF and no
I/O error and count<64 before committing output. Close exactly
once for each actual successfully opened file, including malformed
or oversize input, and no close of failed open. Parser itself
owns no heap or borrowed buffer past the call. Accept exact
unsigned decimal with checked U64 accumulation, ASCII whitespace,
one scalar or exact quota/period pair. Reject signs, embedded NUL,
trailing junk, truncated/missing pair, overlength and overflow
without partially committing output. Explicit max token recognized
only as exact token; memory.max max means no clamp/skip used
read; cpu.max max with valid period leaves previously measured
quota/period unchanged (same prior fscanf behavior for token max).
Numeric valid memory cap/usage still cap-minus-min(cap,used),
then min with earlier available memory. Missing/invalid usage
preserves used=0, as original code did. Valid numeric quota and
period both committed, including zero (existing job policy still
determines interpretation). Malformed input now fails closed
instead of accepting a prefix/sign with scanf. This changes no
valid kernel-format result. Hosted maintenance shares genuine
bounded valid controller semantics; no Linux other-target or
Windows validation claim.

Actual new fixture has 25 scalar/CPU boundary or malformed
parser predicates (14 scalar,9 pair, embedded NUL and full
packet), eight real file limit situations (finite cap and quota,
max, overused, unavailable usage, invalid, oversize, all missing,
invalid current), two further output-preservation controls on
oversized/missing read. Exact shared apply_cgroup_limits is
exercised on only task-owned local fixture file paths with genuine
selected FILE/std io operations, no real system or cgroup mutation.
Expected path sequence checks skipping memory.current when max,
missing or invalid cap. The actual runner invokes one Native
compile, actual internal link, actual target, checks selected
physical cstdio and actual imported fopen/fread/fclose/ferror/feof
without scanf, actual target42, exact ordered physical read-only
open attempts and matching close for every accepted descriptor.
It measures all raw actual read calls, EOF reads and returned
bytes per file, forces a bounded refusal on full/oversized input,
verifies task-owned input bytes unchanged and no actual target
writes. It also records actual syscall counts (including FILE
provider allocation activity if present, not claiming no total
runtime allocations). No external process/network. Hard30s target
timeout with tracer kill-on-exit; failure raw retained and no
automatic rerun. Total bytes and timing only after actual run.

After the matching current CP29 selected Native fixture gate,
the one actual original required cxrt probe reports the next
genuine semantic or Strict blocker; no repeated earlier RAM,
worker, affinity, or direct negative tests. No general integer/
pointer/ABI/lifetime/Strict proof or full self-host generation
claim. Current S40 only.

## Actual CP30 shared production parser gate

First matching CP29 selected actual Native gate PASS3/3 outer
2.800173102 s, raw
`/evidence/S40/receipts/native-cgroup-limits-direct`.
Actual compile1.287947822 s, object12168 B, 61231 dependency
bytes/35 real identities/163 probes including selected cstdio
and exact shared production header. Actual object imports
fopen/fread/fclose/ferror/feof, no scanf. Real validated internal
link .920832669 s, executable33120 B/10 objects/516 relocations,
26 archive members decoded/seven selected. Actual target42
.137445375 s completed all25 parser boundary/malformed predicates,
eight genuine shared limit file cases, and two output preservation
controls. Exact ordered 22 actual openat calls for read-only task
leaf paths, 18 success/four missing failed, 18 matching close,
33 actual reads returning311 bytes including 15 EOF reads.
Three full/oversize reads each consumed exactly64 and were refused.
No target writes, no unrelated path or external executable/network;
actual fixture contents unchanged. Actual runtime FILE allocation
activity was18 mmap and18 munmap, 1278 requested bytes each,
not claimed absent; parser
itself uses its bounded stack packet. Trace bytes1062 compile,
933 link, 7513 target, total9508. No CXC producer rebuild or
previous worker/RAM test repeated.

## Actual original required source frontier

One genuine changed original cxrt source action, same matching
CP29 installed SDK and actual C++29 Strict Native Linux freestanding
manifest scope, raw
`/evidence/S40/receipts/cxrt-selected-cgroup-limits-frontier`.
Actual compile3.049680104 s, outer3.279411499 s, rc1, one complete
semantic undeclared-name diagnostic at cxrt.cpp:37:19 with written
token range37:19..21, now std::max(1u,
detail::dispatch_hardware_concurrency()) rather than the previous
std::fscanf. No object, native link or target. The real counted
cgroup dependency therefore crossed the prior source blocker,
but this does not prove the original whole Strict source or
selfhost. No repeated probe.
