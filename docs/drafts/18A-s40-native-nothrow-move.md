# S40 G1 CP75: selected genuine move exception predicates

CP74 sole actual original main crossed identity_tag and stopped
json.hpp21173:14..42 (rc1 4.007747025s, one complete/zero omitted,
no obj/link/target), undeclared std::is_nothrow_move_constructible
in basic_json copy assignment conditional noexcept (21172-77).
Same actual five-condition expression also explicitly requires
is_nothrow_move_assignable for enum/value payload/base. Actual
earlier iterator adapter move conditions (5496-5510) and later
swap conditions (23411-30) use the same two class spellings.

Selected type_traits exact two class wrappers only. Existing
Native __is_nothrow_constructible, __is_nothrow_assignable and
__add_lvalue_reference/__add_rvalue_reference supply true typed
unevaluated initialization/destruction, assignment and reference
collapse (non-referenceable forms preserved by transforms).
[meta.unary.prop](https://eel.is/c++draft/meta.unary.prop)
defines the corresponding move predicates by these reference
categories and the construct/assign no-throw conditions.
No _v, unrelated traits, compiler rule, provider/manifest change,
vendor edit, broad standard trait or ABI/ownership/Strict claim.

Planned actual measurement (not yet run): 30 static assertions,
actual enum/union/base, nonthrow/throwing/deleted/copy-only
constructor and assignment, throwing destructor, const/ref/void/
qualified function, selected owned string, dependent five-condition
noexcept true/false copied from actual shape (not vendor body).
Real selected Native target verifies enum and active union transfer,
tracked owner one move/one assignment/three destruction events,
and actual string allocation pointer transfer with empty sources.
Actual dependency identities, typed/ELF/disassembly/relocations,
internal link target42, matched map/release trace (no synthetic
runtime work). Two independent contradictory throw predicates
compile-only actual refusal; Strict arbitrary pointer indexing
continues fail closed, no negative objects. If actual existing
intrinsic gives incorrect result, retain exact first diagnostic,
route compiler owner; no fabricated trait specialization or
weaker tests. Matching selected positive only, then sole actual
causal original entry probe. No full Native Strict self-bootstrap.

## CP75 measured actual direct gate

Actual final CP74 compiler, genuine selected SDK with explicit
owned type_traits/source header overlay. Raw
/evidence/S40/receipts/native-nothrow-move-direct; PASS6/6 first,
outer bash time8.169s. Compile2.337151822s, internal link1.619484739s,
actual target42 .040280023s. 30 static assertions including
three real dependent noexcept expressions, actual enum and
active union transfer, exactly one tracked move/one assignment/
three destructions, genuine selected string pointer transfer and
empty moved-from owners. Actual physical 2 mmap/2 exact matched
munmap, 160B mapped and released (104 and56). 34 actual input
identities/89451B/122probes, object21648B, 46 real functions,
1059 LowIR/758 MIR instructions/3835 code bytes/152 object reloc,
internal link6obj184reloc/image12288B. Both contradictory
throwing constructor/assignment controls actual rc1/static
assertion failed at4:1 (1.344619835s/1.290705947s). Strict
actual refused rc1 CXN0001 unsupported (1.208778480s),
no negative object. Actual trace3338751B. Matching installed
positive and sole original causal probe pending. No claim
of generic Strict ownership or complete native self-bootstrap.

## CP75 measured matching installed and original frontier

Actual matching selected installed runtime, no source header
overlay, /evidence/S40/receipts/native-nothrow-move-installed.
PASS3/3 compile2.108986707s/link1.520502612s/target42 .033455136s,
34 dependency identities89451B/214 probes, actual object21648B,
image12288B/6obj184reloc, two exact mappings/releases160B,
same runtime assertions and 30 static identities, trace1380297B.
No negative replay. Sole actual original main raw
/evidence/S40/receipts/cx-entry-selected-g1-cp75-nothrow-move,
rc1 4.170067998s, one complete semantic diagnostic / 0 omitted,
now CX-owned src/cps_model_cli.hpp11:9..27 no viable function
for call cps_model_operation(operation). Prior vendor move
trait expression crossed. Actual signature takes std::string_view,
argument from Options::cps_operation. No object/link/target;
vendor parse progress is not full vendor instantiation, main
acceptance or Native Strict self-bootstrap.
