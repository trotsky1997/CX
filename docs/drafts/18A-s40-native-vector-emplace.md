# S40 G1 CP93: selected finite same-value rvalue emplacement

CP92 actual matching vendor descriptor crosses replace to
json.hpp9483:53..64 no member, actual rc1 4.506182679s, no object/link/
target raw native-descriptor-text-replace-cp92. Actual SAX handle_value
calls ref_stack.back()->m_data.m_value.array->emplace_back(std::move(value))
and then takes actual back element address. Array_t selected vector of
value type basic_json. No selected emplace_back, but actual existing
guarded push_back(T&&) delegates try_push_back with nonthrowing element
movement and same-owner source index rebinding before growth, checked
length/allocation and rollback on refusal. Actual back reference.
https://eel.is/c++draft/vector.modifiers defines emplacement return
reference and reallocation invalidation; finite selected same-value
rvalue path only, no arbitrary constructor or variadic emplacement.

Exact new native_vector.hpp reference emplace_back(T&& value), explicit
same complete supported<T> guard and existing push_back(move(value))
then back(). No new owner allocation path/byte shortcut/overlap bypass,
no packed bool/lvalue/multiarg implementation or broader constructor
guarantee; ordinary parameter conversion rules remain unchanged.
Existing exact guard audit manifest adds new callable body and existing
audit runner count48→49, total complete guards77→78. No prior positive
replay; new scope actual runner checks full source guard inventory
read-only and real new operation. No large ENOMEM replay; underlying
allocation/alias path unchanged, not independent new allocation proof.

Planned actual test not run: real move-only Token size4 and selected char
string size40,7 rvalue emplacements, move-only case actual3, two
external in reserved capacity and same-element alias through growth.
Returned refs actual new slots, exact made2/moved5/destroyed7/live0.
Four actual string appends: external in-cap, self alias growth, external
growth, self alias in-cap; preserve two real payload pointers including
counted NUL/high, valid moved-from owners, no stale old reference read.
Physical exactly7 expected owner map/releases (payload extents8,16,40,17,
80,17,160 plus observed allocator metadata), no in-capacity allocation
except construction of independent inputs. Actual selected dependency,
typed/MIR/ELF and internal Native link/target42. Real compile-only
lvalue/multiarg/packed/overaligned/throwing-move/incomplete controls and
Strict failclosed. Matching installed positive after direct only;
actual vendor prior fixture only after matching and root grant.
No vendor change, generic lifetime or full standard vector/Strict
self-bootstrap claim.

## CP93 actual first direct gate

Actual10/10 PASS immutable CP92 selected runtime with only approved
native_vector.hpp source overlay. Raw /evidence/S40/receipts/native-vector-emplace-direct.
Outer20.377s, compile4.199554290s, internal link1.752116486s, target42
.044915694s. Exact affected source guard audit 27 owner public bodies
+2 complete free functions+49 vector public bodies=78 complete guards,
2 shape guards/deleted owner copies unchanged. Prior test not replayed.
Actual 7 rvalue appends, all returned references from real new live slot,
move-only made2/moved5/destroyed7/live0, same-element alias through
growth and in-capacity, two retained independent string payload pointers
(counted5 bytes NUL/high), source moved-from owner valid, no stale prior
vector references used. Actual seven physical matched map/release extents
47,55,79,56,119,56,199B total611B, actual overhead39B above source
payload request, no extra in-capacity append mapping or hidden copy.
No new ENOMEM stress, unchanged source underlying allocation path only.

Actual47 input identities173916B/178 probes,obj63200/image41072,
10 objects1624 validated input relocations, actual ordinary119 functions,
2721 LowIR/2412 MIR,13653 code bytes,549 reported compile relocations.
Total ten action trace6585290B. Real lvalue and multiarg no viable call,
packed no member, actual overalign and throwing-move static assertion
at new native_vector.hpp460, incomplete actual size-of-incomplete-class
at31; all rc1 with no object, respective1.666299780/1.642154971/
1.848880950/2.226027432/1.674958759/1.571960408s. Actual Strict
unsupported CXN0001 rc1 2.941750982s. Matching installed positive
separate; no vendor/main replay or general vector/ownership/Strict claim.

## CP93 matching installed + actual vendor causal frontier

Matching installed positive actual3/3 PASS no source overlay, raw
/evidence/S40/receipts/native-vector-emplace-installed. Compile
2.716934593s/link1.634103464s/target42 .047212829s. Actual47 input
identities173916B/389 probes,obj63200/image41072,10 objects1624
validated relocations,7 exact map/release extents611B,trace1430130B.
Actual guard audit78 and real lifetime/alias/returned reference checks;
negative controls not replayed.

Sole actual previously refused vendor descriptor fixture on matching
SDK, raw /evidence/S40/receipts/native-descriptor-text-vector-emplace-cp93.
Actual semantic rc1 5.567152572s trace769249B, complete one diagnostic
zero omitted, selected native_vector.hpp102:13..25 static assertion.
This is precisely copy_at<U>'s non-string branch
is_same<T,remove_cv_t<U>>::value, NOT supported<T>'s complete element
guard. Diagnostic does not expose actual T/U identities; do not infer
which particular vendor conversion or relax the check. Crossed previous
missing emplace member; actual different operation/instantiation needs
diagnosis. No object/typed/dependency output, link,target,Strict or
original-main replay. CP84 actual descriptor fixture remains incomplete;
no general vendor/runtime/Strict closure claim.
