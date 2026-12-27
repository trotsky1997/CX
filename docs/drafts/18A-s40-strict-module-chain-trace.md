# S40 scoped real dependent-provider Strict module chain

Whole-product self-bootstrap is still blocked; this test addresses one
specific required named-module dependency shape only. C++ primary language
references: [module.import](https://eel.is/c++draft/module.import),
[module.interface](https://eel.is/c++draft/module.interface) and
[module.unit](https://eel.is/c++draft/module.unit). Ordinary non-exported
imports create real interface dependency edges; a transitive non-exported
import does not expose its names in later source lookup. Cycles are
not admissible. No reexport/partitions/header units/general module
ABI or cross-process trusted BMI claim.

Independent actual task-authored six providers form a genuine diamond
base->left,right->join->mid->tail; tail also directly imports base.
Each module exports two concrete C-linkage scalar noexcept definitions,
forwarding or checking real selected imported definitions. Provider
manifest order deliberately differs from dependency order; actual
topological order base,right,left,join,mid,tail and one app.
Actual 7 provider import edges, 1 importer direct edge, 12 retained
typed provider interface records, 6 actual readbacks, 8 interface
reuses, 16 typed bindings, 13 actual provider imported call occurrences
plus 32 importer calls = 45 actual cross-unit edges. App verifies
both values42 and41 for each real final exported function across
eight rounds; no invented calls. Actual source function/edge identities
from combined Strict ownership proof are reconciled against the
13 real physical defined ELF function symbols and direct call
relocation caller/callee edges. No external BMI artifact because
same-process interface registry is the actual proof authority.

One actual grouped Native Strict compile, internal cxclinker and
target42; actual report accepted proved-closed-source, true ABI,
LowIR/machine/object validation, zero unsafe/errors. Capture actual
manifest/interface/object/executable bytes, producer work and
process trace, no external compiler or network. Four controlled
negative source/manifest variants of the same graph: real cycle
base->tail, missing explicit provider named in actual source,
transitive non-exported base name used without direct import, and
late dependent tail body reading uninitialized local. Each must
genuinely refuse without replacing previous accepted combined object
or ownership facts; no negative target executed. Expected graph
diagnostic is precise rather than arbitrary failure. Actual source
and physical acceptance remains pending shared compiler build.
No full Strict self-bootstrap or subsequent phase claimed.

## Measured actual chain and refusal results

Actual unchanged six-provider plus one importer compile accepted
in 1.859394269 s. Exact manifest 1,020 bytes; actual ordered module
units base/right/left/join/mid/tail/app despite deliberately reversed
provider declaration order. Six real in-process interface readbacks,
12 interface records, 2,148 serialized interface bytes
(358/365/358/358/351/358, respectively), 8 actual interface reuses,
16 typed bindings; 7 provider import edges and 13 provider call
occurrences, importer 32, 45 total imported calls. The actual
ownership proof records 7 translation units, 13 functions,
45 edges/cross-unit edges, 13 summary builds and 45 summary
reuses, exact source symbol identities and caller/callee occurrences.

Strict actual accepted 13 checked/runtime/machine functions and
13 C-linkage symbols, 45 selected/runtime/ABI calls, zero unsafe
and errors, true ABI/LowIR/machine/object validation. Actual CFG121
blocks/230 instructions, 243 nodes/230 edges, 255 node evaluations/
242 predecessor reads, 696 scheduler-node/150 scheduler-edge
steps, 25 rounds. Machine303 instructions/352 MIR, 1,075 code
bytes. Actual ELF independently checked all 13 defined functions
and exactly 45 direct code relocations, each caller and callee
matching the typed proof (one per provider call occurrence; main
16 to tail_value and 16 to tail_guard). No external BMI is
trusted or reconstructed; all retained interfaces are actual
same-process producer material. Object9,720 bytes. Internal
cxclinker 0.478994551 s, 2 link objects/55 relocations, validated
executable4,096 bytes. Actual target exit42 in 0.014629227 s.

Actual cycle refusal rc1 in 0.346540352 s, exact "cycle in selected
Strict module provider graph"; actual missing provider refusal
rc1 in 0.311335886 s, "unknown Strict module program provider
trace.missing". Both original accepted object and ownership facts
remained byte-for-byte unchanged. Actual transitive visibility
refusal rc1 in 1.888390927 s, app_visibility.cpp:3:21,
"undeclared function name", also passed the original preservation
assertion before an observer-only mistaken expectation that the
message would include the identifier. Initial actual run outer
5.252365532 s; genuine positive and three negatives retained.
The original temporary output directory was removed at observer
failure. It is not falsely claimed retained.

The original six actual traces were read-only replayed, then
only the missing unsafe control executed. Actual rc1 in
0.979792334 s at tail_unsafe.cppm:7:12, CXN1003
"possibly uninitialized scalar read: bad". Fresh output
object and ownership facts both absent (the completion runner
performed that assertion before an observer-only .cpp/.cppm
filename mismatch). No fabricated prior artifact or prior-byte
preservation claim for this final fresh refusal. Completion
outer 1.249583834 s; both observer mistakes and all original
actual receipts retained. No negative target or repeat valid
target execution.

Combined seven real invocations exactly once: 5 actual CXC
compile/group attempts (one accepted and four refused), 1
internal linker, 1 real target; actual trace891,663 bytes,
280 openat, 227 read, 1,360 newfstatat, 2,894 readlink,
145 mmap, 5 munmap, 27 brk; zero connect, getdents64, statx
or external compiler. The final observer replays both retained
collections only, no additional compiler invocation.
These scoped current-chain findings are not evidence of full
production CX/CXC Native Strict self-bootstrap. No further
stage is claimed.

Final exact read-only replay returned rc0 in 0.322948635 s:
invocations0, replayed_invocations7, actual retained event/exit,
diagnostic, original typed and physical evidence reconciled.
No new compiler, link or target run in this replay; raw
module-chain-independent-final-replay receipts are separate.
