# S40 CP58 proposal — selected Native packed Boolean vector

**Isolated source/test design; no canonical application or actual execution.**

The CP56 original CX main diagnostic identified the actual selected
std::vector<bool,std::allocator<bool>> type, previously rejected by
the generic contiguous object vector safety guard. Real source demand:
nlohmann/json.hpp5851/5856 const arr.size and bool range-for,
5949 actual proxy reference/const-reference trait and const conversion,
parser callback stacks9108/9239/9443/13058+ push/pop/back/empty;
CX cxfmt_cpp.cpp345 count constructor and bit reads/writes,
cxfmt_cpp2_import_layout.cpp141–180 stack, cmake_eval.cpp66 growth
resize(fill), project lock graph reached flags. CXC sema/lookup.cpp
274/943 and analyzer.cpp1034 resize/read/write identifier flags;
gpu_compile/lowir_slot_init_partitions.cpp107–114 assigns count/false;
wasm/linker.cpp273 count; gguf_shards.cpp114 finds a false flag.
The selected actual find/count/fill primitives advance/dereference,
and count uses iterator_traits::difference_type, not subtraction.
No real current direct positional bool insert/erase consumer identified;
those and arbitrary range operations remain explicitly unsupported.

C++ draft references: [vector.bool](https://eel.is/c++draft/vector.bool),
[vector.capacity](https://eel.is/c++draft/vector.capacity),
[container.alloc.reqmts](https://eel.is/c++draft/container.alloc.reqmts).
The Boolean specialization's bit reference and value-only const
reference semantics differ from ordinary contiguous bool objects;
reserve/resize/copy failure and iteration follow the relevant
ordinary ownership contracts. This is the exact finite selected
default-allocator subset, not general standard conformance. It uses
the same actual selected stateless allocator runtime via malloc/free
for initialized packed bytes. Independent native_vector_bool.hpp
is included by actual native_vector.hpp after its primary declaration;
the generic guard remains false for bool. No replacement of general
vector, no fake bool*, data/arrow, contiguous ABI, arbitrary allocator,
reverse or random-access iterator claim.

The owner stores actual byte allocation, bit size and bit capacity;
maximum <= PTRDIFF_MAX bits, safe ceil division n/8+(n%8!=0), guarded
geometric growth, no overflows in rounded capacity. Allocate and
initialize each physical byte before publication, copy only initialized
live bytes, preserve other live bits and clear vacated tail. On real
allocation failure, old pointer/size/capacity/values remain; typed
bad_alloc/length_error/out_of_range use the actual selected runtime.
Copy/reset/move/swap use genuine ownership, deallocate exactly once.
Actual reference proxy byte+mask has const Boolean conversion, typed
assignment from bool/proxy (value first) and flip; no bool address.
Actual iterator stores backing identity and logical bit index with
dereference and increment/equality plus real forward category/traits.
Invalidated proxies/iterators and concurrent same-byte writes remain
ordinary preconditions, not runtime Strict proof.

Actual planned ordinary fixture has initial 1025 and 1033 bit owners,
129/130 requested bytes from real packing, 0/1/7/8/9/63/64/65
boundary bit and neighbor checks, const range, real proxy/iterator
materialization/count/find/fill, stack and identifier-like growth,
initializer-list/count/resize/assign, stale-tail clearance, copy/move/
self/independent ownership and nested vectors, actual typed range and
length errors with state retained. Real Native internal link/target42,
process trace and actual ELF. Separate actual failure-only target in
the same image under task-local 16 MiB RLIMIT_AS, requests 32 MiB
packed bytes, requires genuine failed mmap + typed bad_alloc + retained
state; no successful huge allocation, all successful mapped allocations
must have corresponding actual releases. Trace distinguishes controlled
prlimit wrapper activity from actual target syscalls, not an external
compiler or fallback. Actual ordinary negative no data/no positional
insert and separate actual Strict dynamic-proxy refusal, no object.
No runtime target executes for any negative. Physical byte extents,
allocation/release counts and timings recorded from actual trace, not
predicted measurements. No general Strict ownership/iterator/ABI,
concurrency, broad guard removal or full self-bootstrap claim.
No source or actual test until CP57 immutable and root release.

### CP58 actual direct measurement (final matching CP57 selected compiler)

Root-authorized exclusive gate completed all seven actions on
`installed-g1-cp57-unexpected-local-block-runtime/bin/cxc`. The current
owned source overlay was explicit; this is direct proof, not an installed
CP58 header claim. Raw `/evidence/S40/receipts/native-vector-bool-direct/`
contains every argv, process trace, diagnostic/dependency/typed fact,
ELF, machine, nm, relocation and allocation receipt. Ordinary compile
2.844618778s, internal link 1.668191552s, normal target42 0.144698355s,
restricted failure target42 0.118240531s, no-data refusal 1.996114431s,
no-positional refusal 1.651899786s, Strict refusal 1.935534663s.
Sum of actual seven action times 10.359298096s, physical traces
3,556,933 bytes (not an independently recorded outer gate duration).

Actual accepted dependencies: 161,779 input bytes, 49 identities,
193 probes; complete/cacheable ordinary receipt. Object 98,608 bytes,
image 57,456 bytes, actual internal link ten objects, thirteen archive
inputs, 29 decoded/seven selected archive members, 2,144 input and
2,128 retained relocations, validated inputs/image. Genuine runtime TLS
startup and mapped allocation selected; worker lease false. Actual
compiler stats 138 retained functions, 4,497 LowIR instructions,
4,430 MIR instructions, 29,403 encoded bytes, 202 encode passes,
7,839 encode visits, 410 relaxation checks, 126 specializations,
1,336 class layout requests/1,323 hits, 703 resolution requests,
peak RSS 23,800 KiB. These are real current-work counters, no
synthetic baseline or performance claim against another representation.

Normal target actual initial 1,025/1,033 bits require 129/130 packed
payload bytes, respectively: observed kernel map requests 168/169
bytes with the same 39-byte runtime overhead. 23 successful mappings
and 23 exact address/extent-matched successful releases, 1,729
requested mapping bytes released, no failed maps; not a claim that
physical resident pages consumed only these requested extents.
Actual normal target exercises packed boundaries, range/count/find/fill,
proxy assignment/flip, growth, cleared tails, stack/resize, copy/move/
self/independent owner, nested owner and typed range/length errors.

The same actual image under child-only 16 MiB RLIMIT_AS requested
33,554,432 payload bytes (268,435,456 bits); actual mmap request
33,554,471 bytes returned ENOMEM, zero successful huge allocation.
Actual typed bad_alloc retained old owner contents/capacity/size;
target42. Only two successful target maps (41+96 bytes, 137 total)
and their exact matching releases. prlimit wrapper actions are
separate from target-only trace; no global resource limit change.
No target open/read/write/clone/connect activity in the selected
trace. Actual no-data and no-positional compile negatives rc1 at
3:56 and 3:49, respectively, no member of that name; no objects.
Actual Strict rc1 includes CXN0001 at native_vector_bool.hpp:19:1
(explicit specialization outside native function scope), no object,
validated LowIR/machine/object/ABI false. There is no admission of
runtime packed ownership/proxy/reference/iterator or broad class ABI.
This is the bounded ordinary source capability only; full standard
vector<bool>, generic bool waiver and full Native Strict self-host
remain false. Selected install and actual original consumer causal
probes remain separately pending.

### CP58 matching selected SDK and original consumers (actual)

Matching installed compiler `installed-g1-cp58-upper-bound-packed-bool-runtime`
selected all four vector header identities physically from its own SDK:
`vector`, `cx/vector.hpp`, `cx/native_vector.hpp`,
`cx/native_vector_bool.hpp`. Exact +1 vector-header allowlist; no
new archive or provider. No source overlay. Installed positive actual
3/3: compile 4.033026962s, internal link 1.613707510s, target42
0.069751418s; 161,817 input bytes/49 identities/415 probes, complete
and cacheable ordinary receipt. Object 98,608 bytes, image 57,456
bytes, ten objects, 2,144 input/2,128 retained relocations; actual
23/23 maps/releases, 1,729 requested/released bytes, first two packed
payloads 129/130 and actual map requests 168/169 bytes with 39 bytes
overhead, no failed normal maps. 1,389,727 trace bytes across the
three observed actions. Direct failure/negative controls retained,
not repeated. Raw `/evidence/S40/receipts/native-vector-bool-installed/`.

On the same matching selected SDK, actual original CX main crossed
the prior vector<bool,allocator<bool>> selected guard to
`third_party/include/nlohmann/json.hpp:6632:13`, undeclared name
`std::advance` in iterator_input_adapter::get_character. Actual
compile rc1 4.068283781s, no object/link/target, raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp58-packed-bool/`.
Separately the actual original ordinary required cxfmt layout TU
(role-only, not Strict verification) crossed its prior bool guard to
`src/cxfmt_cpp.cpp:340:29`, no member of that name. Compile rc1
2.330815748s, one native compile, no object/link/target, raw
`/evidence/S40/receipts/cxfmt-cpp-original-packed-bool/`.
Layout source remains lane4 scope. Neither original TU accepted;
the finite ordinary packed owner gate does not establish broader
iterator or full Native Strict self-bootstrap proof.
