# S40 next proposal — exact local unexpected ownership and fieldwise copy

**Isolated source-only controls, no compiler proof or execution.**

Reuse the existing actual positive source rather than duplicate the
prior static-constraint observer fixture:
CXC dev/tests/fixtures/native_unexpected_constraint/main.cpp.
It is exactly a fully initialized named actual DispatchError
(U8 enum callback_failed at offset0 and U64 18446744073709551557
at offset8), followed by a const local std::unexpected CTAD owner
and two immediate const error().kind/index reads. No returned or
stored borrow, no byte observation, no owner copy or aggregate return.
Future real positive is a new matching actual Strict compile, not
reexecution of any prior ordinary or unsupported observer gate.

Prior actual CP50 ordinary constructor copied all16 bytes with
MOVUPS and returned the subobject address via rdi->rax. Actual
owner/record size16 align8, relevant CPU cfg/useDef/pointerOrigins,
typed exact constructor and reference identities and final machine
observed; whole LowIR incomplete. This does not prove padding
initialized or permission to copy/observe it in Strict.
The future proof must identify the actual constructor/record/member
entities and exact selected CTAD and static assertion, fresh local
destination and fully initialized distinct source owner, and lower
only the two actual typed field reads/writes of widths1 and8 at
offsets0 and8. No padding read/write or generic CopyObject16. Actual
LowIR and machine evidence must independently match source and
object/ABI facts. Const getter identity must return only the exact
subobject under its lexical owner, used immediately for the two
typed nested comparisons; no generic pointer or aggregate return.

Six isolated compile-only negative sources distinguish:
- mutable accessor and mutation (outside immutable local scope);
- stored reference (not necessarily invalid C++, but outside this
  initial immediate-borrow proof);
- reference escape (dangling owner lifetime);
- owner copy (separate unproved object-copy lifecycle);
- uninitialized source (no proof of initialized full field inputs);
- raw object-representation/padding observation (no value-only proof).

Do not execute any negative. All must have actual precise fail-closed
findings and no object publication; do not infer a diagnostic code
before observed. Scope-specific report counters, physical object
identity and machine operations will be agreed with the compiler
owner, not predicted as measured. Do not claim padding copy,
mutable accessor, stored/returned borrow, general class template,
public expected runtime or cxrt aggregate ABI admission.
No canonical edit, package change or actual run until the distinct
CP53 pure/prior/later demand controls actually pass and root
authorizes matching runtime scope.


## Actual CP55 source-enrollment diagnostic — incomplete

Matching host build/installed SDK succeeded; actual first diagnostic
source-enrollment raw
`/evidence/S40/receipts/native-unexpected-source-enrollment`.
One actual Strict compile of the retained CXC positive fixture,
compiler `installed-g1-cp55-unexpected-enrollment-stack-epoch-runtime`,
rc1 0.213571226 s, seven actual CXN0001 unsupported findings.
Actual prior selected constraint observed one new/selected demand,
consumed1/remaining0; guide declarations1/selections1, source layout1,
but source constructors0 (expected1), getters0, initialized0, guides0,
destinations0, reads0, enrollments0. Refusal begins at selected
native_unexpected.hpp11:1 template declaration; remaining findings
at header19:1 and original source4:1,5:1,8:5,9:8,10:8.
No object, no LowIR/machine/object/ABI validation, no internal link
or target. The actual runner stopped at the constructor counter
mismatch. All six CX negative sources above are present but **none
were executed** in this checkpoint; not counted as passing.
The actual source/observer prerequisite remains incomplete and the
runtime fieldwise/borrow proof is not admitted. No source changes or
repeat gate; next correction must address the actual first condition.


## Actual CP56 designated initializer observer — still incomplete

Raw `/evidence/S40/receipts/native-unexpected-source-enrollment-designated`.
One matching actual Strict compile of the retained CXC positive fixture,
rc1 0.213043218 s, seven actual CXN0001 unsupported findings.
Actual selected constraint consumed1/remaining0, source layout1,
constructor1 and getter1 (prior CP55 constructors/getters0), guide
declaration1/selection1. Source initialized0 (expected1), guides0,
destinations0, reads0 and enrollments0. Original header11:1 and19:1,
source4:1,5:1,8:5,9:8,10:8 refusal locations remain. Actual no object,
no LowIR/machine/object/ABI validation, internal link or target.
Runner stopped at the initialization counter; again all six CX negative
sources were **not executed** and are not counted as passing.
No fieldwise runtime/borrow proof, no full self-bootstrap and no
repetition or source change in this measurement.


## Actual CP57 source enrollment diagnostic — all seven intended refusals observed

Raw `/evidence/S40/receipts/native-unexpected-source-enrollment-block`.
Actual retained positive source compile rc1 0.392639785 s. Actual
source layout/constructor/getter/initialized/guide/destination each1,
reads2/enrollment1, guide declaration/selection each1, source demands2.
Precise source main.cpp8:23 CXN0001 `unexpected local source enrolled;
fieldwise lowering and ABI proof remain unsupported`. This is real
source enrollment only, deliberately no physical object or runtime.

All six actual CX negative compile-only controls now ran and refused
with zero enrollment, no published object:
mutable-access 0.455613987 s (9:5 unproven scalar-field assignment);
stored-reference0.367851093 s (9:5 reference binding outside initialized
lexical scalar coverage); reference-escape0.538440430 s (9:12 reference
return origin outside native lexical coverage); owner-copy0.457359337 s
(9:5 object lifetime outside fixed scalar-field scope);
uninitialized-source0.475676299 s (7:5 wide record requires fully
initialized mutable lexical owner); padding-observation0.408872378 s
(9:5 local declaration outside scalar coverage, 10:12 array access
lacks exact local scalar storage identity). All actual refusals
CXN0001 unsupported; raw also retains earlier common header and alias
findings. None of seven has accepted LowIR/machine/object/ABI proof,
internal link or target execution. No fieldwise copy, accessor
runtime lifetime, padding, generic class/ABI or full self-bootstrap
admission. No repetition or production source mutation here.
