# S40 actual guarded production optimizer budget narrowing

Current concrete production source use: CXC
`dev/src/opt/optimizer.cpp::parse_inline_limit` parses decimal text via
unsigned long strtoul, rejects zero and >UINT32_MAX, then updates one
of four actual inliner resource limits. Extracted production
`dev/src/support/checked_u32_limit.h` is the actual helper invoked by
that path; zero sentinel for zero/out-of-range, exact u32 otherwise.
Independent fixture includes the actual header from the real CXC
checkout, not a duplicate helper; a runtime scalar relay calls it.
Its 21 distinct boundary/value cases span zero, small practical
resource sizes, 2^31 boundary, UINT32_MAX-1/MAX/+1, multiword
overflow and extreme unsigned LP64 values through UINT64_MAX.
Compare actual returned u32 to exact literals; target42 only if
all 21 pass. Actual `unsigned long` on selected Linux x64 is the
LP64 type, no other target or signed/dynamic cast proof claimed.

Actual related production paths identified without changing them:
ProgramLowering::debug_location uses uint64 line/column and rejects
zero/>UINT32_MAX before narrowing; LowIR Parser::parse_debug_location
uses similar literal guards. Assembly parser assembly_number uses
a dynamic uint32 limit (distinct proof not implied by literal guard);
debug scope/index base addition and signed-to-unsigned narrowing are
additional distinct obligations. The approved scope does not certify
these broader paths or general memory/string operations.

Actual Native Strict report must show one source narrowing, one
physical LowIR narrowing and actual bound-refining CFG guard edges,
with actual checked functions, no unsafe/errors, true ABI/LowIR/
machine/object validation. Actual dependency facts must include the
real production helper header. One genuine internal link and ELF
target42, actual compile/link/run and physical artifact counters
and process audit. Distinct actual lower-bound-only guard cannot
prove an upper bound, must reject original source line4 with
CXN0001 and the exact unsigned LP64 every-CFG-path proof diagnostic,
preserving prior accepted object/dependency facts. No negative
target executed. No full production Strict self-bootstrap claim.
Actual shared producer gate pending.

## Measured actual first result

Independent actual PASS4/4, outer 1.428903060 s. Actual Strict
compile took 0.863658266 s, policy coreWideNarrowingScope
native-lp64-guarded-u32-v1. Exact actual source/LowIR one wide
comparison, one source narrowing, one LowIR narrowing, one
actual bound-refining guard edge; integer rule checks/proved2,
101 actual integer proof work steps, 30 state cells, one integer
rule function. Actual three checked/initialized/runtime/machine
functions and 22 selected/runtime/ABI calls; zero unsafe/errors,
true ABI/LowIR/machine/object validation. CFG69 blocks/119
instructions, 122 nodes/119 edges, 124 node evaluations,
121 predecessor reads, 282 scheduler node/28 scheduler edge
steps, 5 rounds. Machine163 instructions/201 MIR, 630 code bytes.
Actual dependencies 8,671 input bytes/5 identities/8 probes,
including the real CXC production support/checked_u32_limit.h.
No duplicate helper source or substituted host header.

Actual ELF object 4,912 bytes. Internal cxclinker
0.181993516 s, validated 4,096-byte executable, 2 link objects
and 32 relocations. Actual target42 in 0.011631048 s after all
21 genuine boundary results. The lower-only source actually
refused rc1 in 0.176404044 s, CXN0001 unsupported true at
lower_only.cpp:4:12 "unsigned LP64 narrowing lacks a proved
bound on every actual CFG path", plus the actual physical/source
proof disagreement diagnostic at 0:0. Prior accepted object
and dependency facts preserved; no refused target attempted.

Actual combined trace322,546 bytes, 2 CXC compile invocations,
1 internal link and 1 target, 134 openat, 88 read, 639 newfstatat,
641 readlink, 72 mmap, 16 brk, zero connect/getdents64/statx or
external compiler. This proves only the actual bounded unsigned
LP64→u32 guard shape used by the real optimizer helper, not the
entire optimizer, arbitrary memory/size operations or full
production Native Strict generations. No comparison baseline.
