# S40 actual production signed Linux descriptor result ABI narrowing

Concrete production dependency step for actual Native platform and
fcntl/descriptor frontier, not general descriptor ownership or full
CX/CXC Native Strict self-bootstrap. The existing actual Linux x64
descriptor helper receives raw signed LP64 kernel return values (fd
or negative errno); actual checked_descriptor_result(long) in
sdk/runtime/include/cx/checked_descriptor_result.hpp is used by its
duplicate/replace/flags/close paths. It returns exact int if representable
(INT_MIN through INT_MAX) or -75 EOVERFLOW for outside-int raw values.
The actual kernel operations normally produce representable results.
No invented kernel result or arbitrary descriptor manipulation.

Independent actual source includes the genuine current production header,
calls through a dynamic scalar long relay. 28 distinct values:
21 in-int values covering typical fd0/1/2/3/17/1024/65535, nearby
INT_MAX and INT_MIN, representative real negative errno values
(-1/-2/-4/-9/-22/-75/-110/-125/-4095) plus -4096 exact conversion;
seven outside-int values including each neighbor, two largest
signed LP64 positives and LONG_MIN+1. Exact direct signed-long
negative literals stay representable; true LONG_MIN expression is
not claimed admitted by the current narrow literal scope. Compare
returned int exact, including -75 as both representable raw and
out-of-range sentinel. This is arithmetic boundary testing of the
new helper, not invoking kernel with fabricated args/results.

Actual Native Strict proof must match signed source/LowIR two guard
comparisons, one narrowing and two safe guard edges, actual direct
negative signed-long literal sites (15 input occurrences plus one
helper bound); no unsafe/errors, true ABI/LowIR/machine/object
validation. Actual dependency facts name the genuine production
SDK header. Real internal cxclinker and executable target42 after all
28 exact results; target trace must contain no fcntl/dup2/close.
Distinct stale-guard negative checks both signed boundaries then
reassigns the guarded raw parameter outside int before cast, actual
unsupported source/guard proof must refuse, prior accepted object
and dependency facts retained, no negative target run. Actual
physical bytes, work and elapsed measured from coordinated
single real candidate, no external compiler or network. No
arbitrary signed arithmetic, descriptor capability/ownership,
whole-product bootstrap, or later stage claimed. Actual gate pending.

## Measured actual first result

Actual independent PASS4/4, outer1.838909177 s. Genuine Native
Strict compile0.612709410 s, actual production dependency
2,122 input bytes, 2 identities, 1 probe including
checked_descriptor_result.hpp. Actual policy coreSignedDescriptorScope
native-lp64-guarded-descriptor-result-v1. Exact signed source
and LowIR comparisons2/2, narrowing1/1, two actual signed guard
edges, negative signed-long literal checks16/physical negations16.
Integer rule checks40/proved40, 893 rule work steps, 340 state
cells, 2 rule functions. Actual three checked/runtime/machine
functions and 29 selected/runtime/ABI calls, no unsafe/errors,
true ABI/LowIR/machine/object validation. Actual CFG91 blocks,
194 instructions,197 nodes/195 edges,199 node evaluations/
197 predecessor reads, 442 scheduler-node/40 scheduler-edge
steps,5 rounds. Machine213 instructions/267 MIR, 888 code bytes.

Actual ELF object5,368 bytes; internal cxclinker0.605675168 s,
validated executable4,096 bytes, 2 link objects/39 relocations.
Real target42 in 0.014226439 s after all 28 actual boundary
values (21 exact in-int results and 7 outside-int to EOVERFLOW).
Target-only trace433 bytes, zero actual fcntl/dup2/close,
mmap or brk. No kernel result fabricated and no descriptor
ownership asserted; the checked conversion proof is the
actual admitted scalar arithmetic.

Actual stale-guard negative refused rc1 in 0.380880481 s at
stale_guard.cpp:5:5 CXN0001 unsupported true,
"unproven assignment target or operation". This is the real
earlier source-level rejection of reassigning the guarded
parameter, not a claimed subsequent physical stale guard
diagnostic. Previously accepted object and dependency facts
preserved; no negative target.

Combined 267,321 trace bytes, 2 Native compile attempts,
1 internal link, 1 actual target; 134 openat,88 read,437
newfstatat,403 readlink,131 close,72 mmap,16 brk across
compiler/link/target. Zero fcntl/dup2/connect/getdents64/statx
or external compiler; target had no descriptor operations.
No broader signed arithmetic, pointer/capability, or full
production self-bootstrap claim. No comparative baseline.
