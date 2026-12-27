# S40 G1 CP89: selected actual add_pointer trait class

CP88 real matching vendor descriptor fixture crossed char first-of to
json.hpp21473:56..66 undeclared nested-name std::add_pointer, rc1
4.806403616s, no object/link/target. Raw
native-descriptor-text-char-first-of-cp88. Actual get_ref_impl
obj.template get_ptr<typename std::add_pointer<ReferenceType>::type>()
maps the actual const std::string& requested by CX descriptor helper to
const std::string*. Native selected type_traits lacks add_pointer.
Actual analyzer_traits.cpp transformed_type GnuTrait::AddPointer uses
pointer(referee) for referenceable or cv void and otherwise preserves
cv/ref-qualified nonreferenceable function type. Existing compiler
implementation only, no source compiler edits or new runtime operations.

Exact selected std::add_pointer<T> class trait, using type=__add_pointer(T),
actual demanded spelling only; no _t, generic wrapper, pointer conversion
or ownership/lifetime inference. Standard type transformation
https://eel.is/c++draft/meta.trans.ptr . Preserves referent cv, pointer
cv and array extent; type-only pointers to incomplete objects, void,
regular and noexcept functions, qualified function identity. Does not
allocate, decay array or create a pointer object simply by asking type.

Planned actual scope not run: 23 typed identities incl exact dependent
reference-to-pointer and actual const owning string and mutable lvalue
pointer/ref helpers (not vendor mock), same live object/data identity and
counted6 bytes incl NUL/high, mutable string updated through actual ref
and observed through same pointer, scalar lvalue ref and pointer update.
Physical two real owner maps/releases, no trait/helper allocations.
Actual Native dependency/typed/ELF/MIR/disassembly and internal Native
link/target42, exact contradictory cv and array-decay assertions refused,
actual Strict dynamic pointer/ref boundary fails closed. No prior replay.
Matching installed positive only after direct acceptance. Actual vendor
causal fixture solely after matching and separate root authorization.
No false generic ABI/lifetime/ownership, vendor closure or full Native
Strict self-bootstrap claim.

## CP89 actual first direct gate

Actual 6/6 PASS immutable CP88 selected runtime, actual approved selected
type_traits overlay only. Raw /evidence/S40/receipts/native-add-pointer-direct.
Outer10.444s, compile3.537048834s, internal link2.311430559s, target42
.042100658s. Actual23 type identity assertions and three live pointer/ref
pairs, const counted6B NUL/high unchanged, mutable string ref modification
and scalar lvalue update observed through same owner pointer; no copy into
a different owner. Physical 2 exact matched maps56+56B and releases112B,
zero helper/trait allocations, no target external I/O. 34 input identities
91837B/122 probes, object20720B/image12288B, actual 6 linked objects/179
validated relocations. Actual ordinary 44 functions/916 LowIR/750 MIR
instructions,3891 code bytes,147 compiler-reported relocations.
Actual two contradictory pointee-cv and array-flatten assertions rc1
"static assertion failed",1.665829512/1.082738199s respectively;
actual Strict pointer boundary refusal rc1 1.100330587s unsupported
CXN0001, no objects from any negative. Total six action trace3405266B.
Matching installed verification separate; no vendor/main causal action.
Actual scoped pointer trait semantics and live witnessed owner identity
only, no generic borrow lifetime/ownership/ABI/Strict admission.

## CP89 matching installed and actual vendor causal frontier

Matching installed positive actual3/3 PASS no source overlay, raw
/evidence/S40/receipts/native-add-pointer-installed. Compile2.483492449s,
link1.498959807s,target42 .033667906s. Actual34 input identities91837B/
214 probes, object20720B/image12288B,6 objects179 validated input
relocations, exact two56B owner map/release pairs112B, trace1375544B.
Actual23 assertions,3 live owner pointer/ref pairs verified.
No negative replay.

Sole actual previously refused vendor descriptor fixture on matching
SDK, raw /evidence/S40/receipts/native-descriptor-text-add-pointer-cp89.
Actual ordinary semantic rc1 5.004254780s, trace766760B, complete one
diagnostic zero omitted, json.hpp20498:21..23 no viable function for
the call. Crossed std::add_pointer at21473 to actual three-argument
std::move(array->begin(),array->end(),std::back_inserter(stack)) in
json_value::destroy. No object/typed/dependency output, link, target,
Strict or original-main replay. CP84 real descriptor fixture remains
incomplete, no vendor/whole validator or Native Strict closure.
