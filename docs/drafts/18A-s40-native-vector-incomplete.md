# S40 G1 CP72: inert incomplete element declaration, complete actual vector operations

## Actual causal diagnostic and finite source change

Matching CP71 original main crossed is_scalar and refused in
selected native_vector.hpp:24:5 range alignof(T), size of an
incomplete class. Actual raw
/evidence/S40/receipts/cx-entry-selected-g1-cp71-is-scalar,
rc1 3.984037898s, one complete semantic diagnostic/zero omitted,
no object/link/target. The receipt contains no concrete template
argument or instantiation note. Actual vendor source has recursive
array_t=ArrayType<basic_json,AllocatorType<basic_json>> at20264,
json_value array_t pointer and iter_impl's array_t::iterator,
and destroy-local vector<basic_json> at20492; these are real
candidate dependencies, not proof which T caused actual refusal.

[vector.overview](https://eel.is/c++draft/vector.overview) permits
incomplete T at vector specialization instantiation when allocator
completeness requirements are met, requiring completion before
member reference. Existing selected allocator intentionally admits
incomplete type aliases, while actual allocation/construct checks
complete storage. Actual selected vector/owner layout holds only
one byte pointer and size/capacity counters, yet previously both
class-level assertions eagerly demanded alignof/move/dtor of T.

Precise finite source split: two class-level type-only shape guards
retain cv-unqualified, non-bool, non-reference, non-array restriction
and genuine object category check, no query of incomplete layout.
The original alignment<=16, actual noexcept move and destruction
conditions remain in supported<T>, now demanded in every callable
public member body before operation: 48 vector bodies (explicit
default and destructor, construction/assignment, iterator and
read access incl empty/size/data/get_allocator, capacity, modifiers),
27 internal owner bodies (construction/destruction, ownership,
data/capacity/position/range, all modifications and read access),
two actual free allocation/extent boundary functions. The two
deleted owner copy-member declarations stay deleted. Internal
private helpers are reachable only through the checked public
methods. Every body uses static_assert, no runtime guard call,
no blanket waiver or cached fake completion; actual algorithms,
layout, movement, transaction/rollback and packed Bool
specialization unchanged. Exact lexical public body inventory
guard-audit.json is independently checked in both direct and
selected fixture modes, not a substitute for actual execution.
Inert declared layout/aliases are not admission of incomplete
runtime operation. No claim of full standard nested type-reference
timing or generic ownership/ABI/Strict acceptance.

## Planned actual ordinary measurements (not yet run)

Actual forward-declared inert vector size/align before completion,
then real completed object and selected vector owner operations.
Recursive Node with vector<Node> member and complete-operation
definitions after class definition, real nested construction,
growth, deep copy and move, nested value independence, later
reserve and destruction. Actual target asserts made5/copied5/
moved10/destroyed20/live0, existing independent packed bool
neighbor check, no new memory/failure path or raw object copy.
Actual incomplete size/read, allocator access, default construction
refusals; complete overaligned, throwing move, throwing dtor,
generic owner<bool> shape refusals; actual Strict recursive
runtime refusal. No negative object/target. Actual direct compiler,
internal link/target42, dependency/typed/ELF/machine/relocation
and matched allocation/release trace. If actual legal completed
recursive scope fails because semantic completion timing remains,
preserve exact first blocker and route compiler prerequisite;
do not weaken guards or pretend incomplete type completed.
Matching selected positive then sole actual original entry
causal probe if ordinary passes. No broad vendor or full Native
Strict self-host proof. No canonical change/CPU before root
explicit authorization after CP71 immutable.

## CP72 measured direct gate

Actual matching final CP71 Native compiler with explicit canonical
runtime-header overlay, genuine installed selected vector wrapper and
selected runtime; raw /evidence/S40/receipts/native-vector-incomplete-direct.
PASS all 11 actions, outer bash time 19.205s; compile 2.786830069s,
internal link 1.505109961s, target42 .041826239s. Source guard audit
exactly 77 complete checks (2 free/27 owner/48 vector), 2 shape
checks and 2 deleted owner copies. Actual dependencies 46 identities /
159204 bytes / 166 probes; real object 67800 bytes, image41072 bytes,
133 retained functions, 3039 LowIR and 2522 MIR instructions,
14753 code bytes; 622 object relocations and internal link 10 objects,
1609 checked input relocations / 1593 final relocations.
The actual executable verified the inert pre-completion layout,
completed Forward owner, recursive Node growth/deep copy/reserve,
nested write independence, and packed Bool neighbor. Actual
lifetime counts made5/copied5/moved10/destroyed20/live0. Physical
8 mmap/8 munmap, exact address/length matching and 1210 bytes
both allocated/released (55,119,199,199,159,79,359,41).
Actual ordinary negatives all rc1, no artifacts: incomplete
size/allocator/default each one complete diagnostic at
native_vector.hpp31:5 size of an incomplete class (2.034793043s/
1.515225894s/1.642384594s); overalign/throwing move/throwing dtor
at412:25 static assertion failed (1.459569592s/1.574377836s/
1.564701553s); generic owner<bool> at54:5 static assertion failed
plus exact instantiation note (1.976361032s). Actual Strict
recursive runtime refused rc1 2.264575611s, no object. All actual
trace bytes 7214040. No change to packed specialization or
selected header count. No full standard vector, generic Strict
ownership, original vendor type instantiation identity or full
Native Strict self-bootstrap claim; matching installed physical
positive and sole causal original probe pending.

## CP72 measured coherent selected SDK and causal original

Matching actual installed CP72 expected-return-observation-vector
runtime, no runtime source overlay, raw
/evidence/S40/receipts/native-vector-incomplete-installed.
PASS3/3 compile3.497664099s/link1.527193071s/target42 .039020010s,
46 input identities /159204B/375 probes, unchanged object67800B,
image41072B/10obj1593 reloc; exact same 77 complete-body guard
audit, 8 mmap and 8 matched releases1210B, lifetime 5/5/10/20/0;
1423017 actual trace bytes. No negative replay.
Sole actual original main /evidence/S40/receipts/
cx-entry-selected-g1-cp72-vector-incomplete rc1 3.837274625s,
one complete semantic diagnostic/0 omitted, now selected
type_traits27:73..90 __is_constructible(T,Args...) with
"Native parenthesized aggregate requires 1 to 64 flat arithmetic
fields". Actual include trace linked_container.hpp10 ->
forward_list.hpp8 -> json.hpp173. No object/link/target.
The prior eager incomplete layout refusal crossed; actual concrete
type/argument set of this new diagnostic not present in receipt.
No original acceptance, runtime aggregate expansion or full
Native Strict self-bootstrap claim.
