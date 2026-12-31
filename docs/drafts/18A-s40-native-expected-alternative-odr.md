# S40 CP45 proposal — actual expected-alternative ODR demand controls

**Isolated test source, not executed or published. Ordinary Native only.**

The retained CP45 ordinary value-only gate actually emitted two local
8-byte constant images used by array initializers and four weak one-byte
COMDAT objects: U64 and DispatchError alternative::valid, inherited
integral_constant<bool,true/false>::value. That evidence is immutable and
does not say the objects can be removed unconditionally.

Two actual consumer TUs include the same selected production constraint
header and actual DispatchError type. One orders pure constant array
extent before namespace-scope pointer/reference initializers; the other
orders address/reference initializers before the same extents. These
are source declaration orders, not a claim about actual compiler internal
demand traversal. Each TU takes the address/const-reference of both
actual valid objects and both actual inherited Boolean value objects.
Getters cross the actual C ABI boundary and each TU checks its own address/reference identity, and the second TU
compares all four canonical addresses across TUs, ensures the four objects are
distinct, actually dereferences 3 true + 1 false objects, and checks
the two value-derived arrays in each TU. No expected instance, no
runtime declval, no allocation or external input.

Future actual gate: compile each TU ordinary Native once, retain raw
symbols, section groups and relocations for each of the four precise
members (not just symbol count). Require actual one-byte object storage
somewhere in the two-TU program and actual named relocation provenance
from each TU, while recording rather than forcing the earlier weak-COMDAT
representation. Actual internal link first+second TU,
target42. Matching Strict proof may omit only genuinely undemanded
material; ordinary positive must retain these true address/ref demands
in both declaration orders. Do not require the prior local constant
images to disappear or repeat the broad previous ordinary gate.
No whole variable-template, runtime expected, ownership or aggregate
ABI proof. Await lane1 exact candidate and root execution authorization.


## Actual CP45 selected matching ODR gate — passed

Raw `/evidence/S40/receipts/native-expected-alternative-odr`.
Matching corrected selected compiler and installed alternative
header, no source overlay. Actual value-first compile1.141234434 s,
object3056 B,16164 dependency bytes/18 identities/118 probes;
address-first compile1.135088538 s, object3680 B,17103 dependency
bytes/18 identities/118 probes. Actual both TUs each retained all
four distinct one-byte WEAK OBJECT COMDAT definitions and exactly
two named relocations per object per TU: 8 actual member definitions
and16 matching relocation edges across the two input objects.
This is actual weak-COMDAT material, not an observer assumption.
All four definition identities match their prior actual names.
Actual internal link1.615724047 s,3 objects/55 relocations,
image8219 B; target42 0.028712288 s, target execve/exit_group only,
no allocation or output;1819792 trace bytes. Actual same-TU
identity checks, cross-TU equality of all four canonical addresses,
all distinct4 and dereference3true/1false, plus both pairs of
array reads passed in the actual target. The two declaration
orders are genuine source orders, not inferred internal demand orders.
Pure value-only ordinary correction removed undemanded weak members
in the separate observed fixture; genuine addressed members are
retained here. No repeated prior test, no runtime expected/ownership
or full Strict self-bootstrap claim.
