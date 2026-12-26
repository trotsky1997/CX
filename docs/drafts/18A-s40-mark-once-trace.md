# S40 actual production mark_once qualifier flag owner proof

Concrete production dependency step, not whole Native Strict self-bootstrap.
Current actual parser syntax/parser_declarators.cpp final/override suffix
selects a seen flag and refuses repeated virt-specifier; analyzer
sema/analyzer_virtual.cpp similarly checks is_final/is_override and emits
the actual repeated qualifier diagnostic. The extracted real project
support/mark_once.h global inline bool mark_once(bool& seen) performs the
read, first-write and duplicate return. Only the helper and admitted
direct initialized local mutable bool owners are checked here; surrounding
conditional reference selection, parser/analyzer full source, arbitrary
aliases, forwarding, unknown calls and global owner lifetimes are not
certified by the helper proof.

Independent actual C++ source includes the genuine current helper header,
not a local equivalent. Four lexical scopes each create separate
final_seen/override_seen initialized bool objects (same spelling,
eight distinct local owners). Four explicit no-loop qualifier orders:
final/override/final/override, override/final/override/final,
final/final/override/override, override/override/final/final.
Each actual mark_once result distinguishes first qualifier vs duplicate;
after every call the selected flag must be true and the other actual
flag must remain exact. 16 direct source call occurrences, eight first
marks/eight duplicate refusals, exact owner and state isolation.
Target42 only if every real assertion holds.

Actual Native Strict proof requires one mutable bool formal/read/write,
16 actual checked mutable bool owner arguments and 16 LowIR calls,
one actual formal LowIR read/write, selected call checks, zero unsafe/
errors, true ABI/LowIR/machine/object validation. Actual dependency facts
must identify the production mark_once header; real internal cxclinker
and ELF executable target42. Observe genuine compiler/link/target
processes and actual work/timings, no external fallback or network.
Distinct negative requests mark_once on a namespace-scope bool owner,
outside the admitted active initialized local owner boundary; actual
source proof refuses original source and preserves prior accepted
object/dependency facts, no negative target executed. No claim of
whole CXC/CX self-host or arbitrary mutable reference support.
Actual shared candidate and scoped gate pending.

## Measured actual first result

Actual independent PASS4/4, outer1.065916960 s. Genuine production
helper compile0.380627882 s; dependency facts exactly 3,008
input bytes, 2 identities and 2 probes, including actual
support/mark_once.h. Native policy coreMutableBoolScope
native-same-tu-mutable-bool-v1. Exact actual mutable bool
parameter1/argument16/read1/write1; physical LowIR calls16,
formal read1/write1. Actual two checked/runtime/machine/ABI
functions, 16 selected/runtime/ABI calls; no unsafe/errors,
true ABI/LowIR/machine/object validation. CFG149 blocks/322
instructions, 324 nodes/322 edges, 561 node evaluations and
559 predecessor reads, 2,009 scheduler node/881 edge steps,
203 rounds; machine291 instructions/387 MIR, 1,188 code bytes.
Actual ELF object5,480 bytes, internal cxclinker0.194962356 s,
validated executable4,096 bytes, 2 link objects/26 relocations.
Real target42 in 0.011228480 s, all four actual qualifier
sequences, eight independent local owners and 16 call results/
post-owner state assertions accepted.

Actual nonlocal owner refusal rc1 in 0.288957925 s, CXN0001
unsupported true at nonlocal_owner.cpp:3:1 "global object outside
native scalar scope" and exact direct mutable bool argument
at 5:19 "mutable bool call requires a direct initialized local
owner without a live loan". Previous accepted object and
dependency facts preserved; no negative target.

Combined actual trace272,811 bytes, 2 Native compiles, 1
internal link, 1 actual target; 135 openat, 91 read,
479 newfstatat, 482 readlink, 72 mmap, 16 brk; zero connect,
getdents64/statx or external compiler. No generalized parser
conditional-reference or full production Strict proof claimed.
All elapsed observations actual, no baseline.
