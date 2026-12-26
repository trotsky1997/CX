# S40 actual production interpreter input range end proof

Concrete production dependency shape, not full CX/CXC Native Strict
self-bootstrap. Current CXC dev/cxc_interpret_input_plan.h
plan_interpret_inputs receives complete frontend argv and rest suffix;
offset must be nonzero (argv[0] not part of rest), offset≤total and
count≤total-offset. The real production extraction
dev/src/support/checked_input_range_end.h, in cxc::interpretation,
caches and reuses the validated scalar rest_end value for the
frontend suffix. It returns0 for invalid origin/range and otherwise
offset+count, including zero count when offset is positive.
Actual enclosing vector comparison, indexing/iterators, string
ownership and argv construction remain separate obligations; the
current narrow proof only checks three distinct immutable LP64
scalar parameter origins and guarded arithmetic.

Independent actual source includes the genuine production helper,
dynamic scalar relay with exactly three unsigned long parameters.
30 distinct arithmetic cases: 15 accepted endpoints/15 refused,
empty total, offset0 refusal, offset1 and exact end, valid zero
count and invalid past-end, practical argv/source-count sizes
and UINT64_MAX/adjacent offsets and residual count limits,
including rejected wrap to both zero and nonzero. No actual
enormous container, pointer arithmetic, vector indexing, or memory
allocation is attempted. Target42 only after all 30 actual returned
values match their exact expected ends/sentinel.

Actual Native Strict must prove one source/LowIR range addition,
three actual guard edges (offset nonzero, offset≤total, residual
count guard), three helper wide comparisons plus 30 output
comparisons and one source/LowIR subtraction. Genuine dependency
facts name the actual production helper; true ABI/LowIR/machine/
object validation and zero unsafe/errors. Real internal cxclinker
and validated ELF executable target42; actual target mmap/brk
zero. Distinct stale guard negative establishes both checks then
reassigns offset to UINT64_MAX before addition, invalidating the
immutable proof origin; actual unsupported diagnostic, prior
accepted object/dependency receipt unchanged, no refused target.
Real process/physical/work elapsed evidence, no foreign compiler,
network or whole interpreter/container proof. Shared candidate
pending, no subsequent stage.

## Measured actual first result

Actual independent PASS4/4, outer3.414868176 s. Genuine Native
Strict compile1.495072531 s, actual dependency work5,896 input
bytes,5 identities/8 probes, including real production
support/checked_input_range_end.h. Policy coreInputRangeScope
native-lp64-guarded-input-range-v1. Exact actual wide
comparison source/LowIR33/33, subtraction1/1, range addition1/1
and three actual guard edges. Integer rule checks35/proved35,
1,004 rule work steps,300 state cells,2 rule functions.
Actual three checked/runtime/machine functions,31
selected/runtime/ABI calls,99 ABI parameter/register argument
checks, zero unsafe/errors, true ABI/LowIR/machine/object
validation. CFG98 blocks/181 instructions,184 nodes/183 edges,
190 node evaluations/189 predecessor reads,452 scheduler-node/
70 scheduler-edge steps,9 rounds. Machine261 instructions/
320 MIR,1,124 code bytes.

Actual ELF object5,848 bytes; internal cxclinker0.762594069 s,
validated executable4,096 bytes,2 link objects/41 relocations.
Genuine target exit42 in0.015632589 s after all 30 exact
boundary results (15 accepted,15 refused). Target trace395
bytes with actual mmap/brk zero; no container operations
or real large allocation requested in fixture.

Actual stale-offset negative refused rc1 in0.750256689 s:
CXN0001 unsupported true at stale_guard.cpp:5:5,
"unproven assignment target or operation". This is the actual
earlier rejection of a mutated guarded parameter, not a
claimed later physical stale-range relation diagnostic.
Previous accepted object/dependency facts preserved; no
negative target run. Actual positive proof independently
reconciles the three immutable parameter guard edges.

Combined actual 326,075 trace bytes, 2 Native compile
attempts,1 internal linker,1 target;134 openat,88 read,
639 newfstatat,641 readlink,72 mmap,16 brk across tools;
target mmap/brk0. Zero connect/getdents64/statx or external
compiler. No pointer, iterator, container, arbitrary alias,
or whole production strict self-bootstrap proof claimed.
Elapsed values are actual observations, not comparative
performance.
