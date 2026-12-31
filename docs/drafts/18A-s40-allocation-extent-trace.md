# S40 real production allocator extent LP64 guarded addition

Concrete current production prerequisite, not a general allocator or
whole Native Strict self-bootstrap proof. Actual CXC
sdk/runtime/host.cpp cxcrt_allocate normalizes zero requested size to1,
validates power-of-two/nonzero alignment and minimum alignof(Block),
computes overhead alignment-1+sizeof(Block), then needs a checked
extent under PTRDIFF_MAX before requesting the real OS allocation.
The extracted actual project header
sdk/runtime/include/cx/checked_allocation_extent.hpp supplies
cx::rt::checked_allocation_extent(size,overhead) in real production:
first reject size above LP64 PTRDIFF_MAX, then reject overhead above
PTRDIFF_MAX-size, else return exact sum. Returns0 for invalid or
mathematical zero; actual caller normalizes zero before the helper, so
the sentinel is unambiguous there. This proof does not certify alignment
arithmetic, raw header pointer arithmetic, arbitrary ownership or OS
allocation.

Independent actual fixture includes the genuine current CXC production
header from project-owned source, not a duplicated helper. Dynamic
scalar relay passes each exact two-operand input; 28 distinct cases
span zero/raw sentinel and normalized size1, usual LP64 Block24/
alignment-derived overhead31,39,87,4119; exact PTRDIFF_MAX with
each overhead and just below/above boundary; oversize 2^63 and
UINT64_MAX inputs, including maximum power-of-two alignment-shaped
overhead. Verify exact u64 return (zero rejection), no actual memory
allocation requested for these mathematical extents. Real target42
only after all 28 accepted values/refusals; target syscall trace
must have no mmap/brk. No huge or invalid allocation is attempted.

Actual Native Strict requires one source/LowIR wide addition, actual
bound-refining CFG guard edges, one source/LowIR subtraction forming
the bound, checked actual functions and direct calls, zero unsafe/
errors and true ABI/LowIR/machine/object validation. Actual dependency
facts identify the real production helper. Real internal linker and
validated ELF target, actual work/physical bytes/elapsed and process
audit. Distinct stale-guard negative tests both proper preconditions
then reassigns size to PTRDIFF_MAX before the addition; the prior bound
origin is no longer valid. Actual unsupported source/CFG proof must
refuse, previous accepted object/dependency facts byte-preserved,
no negative target run. No arbitrary pointer/heap runtime proof,
no full production Strict self-host, no further stage.
Actual shared producer gate pending.

## Measured actual first result

Actual independent PASS4/4, outer1.133674198 s.
Native Strict compile0.381645157 s; dependency facts 2,812
input bytes/2 actual identities/1 probe including the genuine
production checked_allocation_extent.hpp. Actual policy
coreWideAdditionScope native-lp64-ptrdiff-guarded-addition-v1.
Exact source/LowIR wide comparisons30, source/LowIR addition1,
two actual addition guard edges, source/LowIR subtraction1;
integer rule checks32/proved32, 793 actual integer proof steps,
232 state cells and 2 integer rule functions. Actual three
checked/runtime/machine functions, 29 selected/runtime/ABI calls,
62 parameter/register ABI checks, zero unsafe/errors, true
ABI/LowIR/machine/object validation. CFG91 blocks/163 instructions,
166 nodes/164 edges, 170 node evaluations/168 predecessor reads,
394 scheduler-node/50 scheduler-edge steps, 7 rounds.
224 machine instructions,269 MIR,1,054 code bytes.

Actual ELF object5,520 bytes; internal cxclinker0.313851380 s,
validated executable4,096 bytes, 2 link objects/39 relocations.
Target exit42 in 0.009771802 s after all 28 genuine extent
boundary results. Target-only trace411 bytes, no mmap or brk
(actual pure arithmetic; neither enormous nor ordinary memory
allocation requested by the fixture).

Actual stale-guard negative refused rc1 in 0.233386787 s,
CXN0001 unsupported true at stale_guard.cpp:5:5 "unproven
assignment target or operation". This is the actual earlier
source-level rejection of reassigning the guarded parameter,
not a claimed subsequent physical stale-guard-path diagnostic.
Prior accepted object and dependency facts preserved; no
negative target run. The physical guarded-addition proof of
the positive producer is independently real as above.

Combined actual trace261,887 bytes, two Native compile attempts,
one internal link and one target, 134 openat, 88 read, 437
newfstatat, 403 readlink, 72 mmap, 16 brk across compiler/link/
target; target's own mmap/brk zero. Zero connect, getdents64,
statx or external compiler. No actual allocator ownership/
pointer safety or whole-production bootstrap claim. No
comparative performance baseline or later stage.
