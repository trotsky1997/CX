# S40 real production Linux wait-status arithmetic proof

Concrete driver/runtime dependency step. Actual project helper
sdk/runtime/include/cx/linux_wait_status.hpp
cx::rt::decode_linux_wait_status(int) noexcept implements the narrow
Linux result mapping needed by current production: mask low seven bits,
zero indicates normal exit and returns high exit byte; low bits127
return the existing fallback2 for non-terminated stop/continue status;
otherwise return 128+termination signal, with core-dump bit excluded
from signal number. This is the driver's result convention, not a
claim that POSIX mandates fallback2 or 128+signal. Primary wait status
interface reference [Linux wait(2)](https://man7.org/linux/man-pages/man2/wait.2.html).
Actual existing raw system runtime uses the same Linux status bit
fields. No claim of arbitrary status capture, process lifecycle or
real process control from the arithmetic witness.

Independent actual C++ fixture includes the genuine project helper,
dynamic i32 scalar relay, 40 distinct *synthetic status words*:
10 normal exit codes including0,42,127,255;14 non-core
termination-signal words;8 termination-signal words with core bit;
8 stopped/continued patterns including continued and high-word
stopped statuses. Compare exact returned interpretation; no actual
subprocess, signal or wait operation. Target42 only if all 40
genuine helper results match. No fake kernel event is claimed.

Actual Native Strict existing integer rule proof checks/proves four
actual arithmetic operations of the helper (AND masks127/255,
right shift8 and bound-proved signed addition of128). Real source
closure and machine/ELF validation, actual dependency facts identify
genuine production header. Real internal cxclinker and actual target,
trace must contain zero fork/vfork/clone/clone3/wait4/waitid target
operations. Distinct high nonnegative mask0x7fffffff negative still
cannot bound 128+masked value within signed int; actual CX3008
original source addition, prior accepted object/dependency facts
preserved, no negative target run. Exact actual physical/elapsed
process and work counts, no external fallback or benchmark.
No generic arbitrary signed bitwise safety, process management,
or full Native Strict production bootstrap claim. Current shared
candidate gate pending.

## Measured actual first result

Actual independent PASS4/4, outer7.839919720 s. Genuine Native
Strict compile4.343222638 s, actual dependencies2,945 input bytes/
2 identities/1 probe including the production linux_wait_status.hpp.
Integer rule checks4/proved4, one rule function, 33 state cells,
102 actual rule work steps. Three checked/runtime/machine
functions, 41 selected/runtime/ABI calls, zero unsafe/errors,
true ABI/LowIR/machine/object validation. CFG129 blocks/
225 instructions, 228 nodes/225 edges, 233 node evaluations,
230 predecessor reads, 525 scheduler-node/53 scheduler-edge
steps, 8 rounds; machine304 instructions/382 MIR,
1,229 code bytes. Actual ELF object6,160 bytes, internal
cxclinker1.579767737 s, validated executable4,096 bytes,
2 link objects/51 relocations. Real target42 in0.030956301 s,
all 40 synthetic status words (10 normal,14 signal,8 core,
8 stopped/continued) exactly checked. Actual target trace395
bytes, zero wait4/waitid/fork/vfork/clone/clone3 or descriptor
operations. No actual child event claimed.

Actual high mask refusal rc1 in1.122325074 s, CX3008 unsupported
true at high_mask.cpp:4:12 "signed integer range safety is unproved".
Prior accepted object and dependency facts preserved, no
negative target. Actual combined265,386 trace bytes (2 compile,
1 internal link,1 target);134 openat,88 read,437 newfstatat,
403 readlink,131 close,72 mmap,16 brk; zero external network,
process clone/fork/wait or foreign compiler. Current pure
helper scope only, not process lifecycle or whole Native
Strict bootstrap. No rerun or comparative benchmark.
