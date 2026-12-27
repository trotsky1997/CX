# S40 CP49: actual formatter synchronous counted borrow boundary

Actual original cxfmt_module_imports.cpp after true counted ownership
migration advanced to has_line_break(layout.gaps[i]), line157:41-54 no viable
function for call. Actual ordinary 2.189402306 s rc1, one Native compile,
no object/link/target. Raw /evidence/S40/receipts/cxfmt-module-imports-original-owned-view.
Actual same owner-to-view implicit conversion was never supplied by selected
finite owning string. Existing formatter also line178/179 line_breaks and
indent_of receive owning gaps after format_declaration, which can change
storage. Avoid lifetime assumptions: explicit fresh synchronous borrow on
each exact three call sites, no stored view over mutation. Actual source
owner remains live and unchanged during each use.

Extend the existing private cxfmt_owned_view.hpp with a genuine explicit
borrow_format_bytes(const std::string&) returning counted string_view from
actual data/size. Delete std::string&& and const std::string&& overloads;
no public generic implicit conversion, no ownership copy, no compatibility
facade, no extra SDK headers. The formatter's previous four owned conversions
and counted append remain untouched. Default empty owner's data and size
preserved, actual live caller extent precondition, no arbitrary lifetime or
Strict proof. Same source for hosted and Native.

Distinct actual shared helper fixture only new borrowed-role controls:
default empty owner identity, const live owner NUL/high/CRLF exact bytes,
discard view before mutation/append, fresh same-owner identity and updated
extent7, real substring owner+5 and non-whitespace check, immutable owner
identity. Actual target42 and exact allocation/release pairs for real owners,
temporary and const rvalue actual deleted overload refusals, readonly byte
assignment actual refusal, same-source Strict rejection. Optional meaningful
same-source host target, not a Native product or repeated previous ownership
gate. Then one original formatter ordinary compile-only using matching actual
selected SDK, no accepted source or full product claim without actual proof.

Isolated source/tests/doc before CP48 immutable; not yet actual execution.

## Actual distinct borrow helper gate and formatter frontier

First real Native and same-source hosted direct 9/9 pass, without previous
owned-view test replay. Raw /evidence/S40/receipts/cxfmt-borrow-view-native-maintenance.
Actual selected final CP48 CXC compile 1.093546068 s, 25864 B ELF/35 inputs,
three actual borrow calls in original consumer, ordinary typed accepted.
Internal link 0.249138711 s, 10 objects/1171 relocations, validated 32880 B
image. Target42 0.016798294 s, 2 mappings/2 exact releases, 4 owner view
identities including fresh extent7. Actual temporary rc1 0.372253563 s and
const rvalue rc1 0.411712952 s deleted overload refusals; readonly rc1
0.391649273 s and same-source Strict rc1 0.972469340 s, no negative objects.
Actual hosted same private helper compile/link 0.631369288 s, 35240 B image,
target42 0.053846588 s, same four owner identities/fresh extent7, no full
product or PCH. No general borrow/lifetime proof.

One actual original formatter ordinary compile current7765 B source using
actual same final CP48 selected SDK, real manifest flags, advanced previous
line157 implicit string-to-view failure to line183:33-35 std::min undeclared
(the count of blank lines). Actual 2.272453722 s rc1, one actual Native CXC,
no fallback/connection, no object/link/target. Raw
/evidence/S40/receipts/cxfmt-module-imports-original-borrow-view.
Actual original source remains blocked, no self-bootstrap generation.
