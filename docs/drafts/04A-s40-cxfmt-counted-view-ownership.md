# S40 CP48: actual formatter counted-view ownership boundary

Actual original cxfmt_module_imports.cpp crossed selected substr to line42
std::string(tail) no viable function. Actual one ordinary Native compile
2.220918973 s rc1, no object/link/target. Raw
/evidence/S40/receipts/cxfmt-module-imports-original-selected-substr.
Current actual module import formatter has 4 same-kind view-to-owned-string
conversions at lines42,126,180 (two) and direct view append185. The real
selected owning char string already implements data/count constructor and
append(data,count); no implicit standard view conversion is needed.

Use a private source-owned helper in cxfmt_owned_view.hpp, same source for
ordinary Native and hosted. Nonempty view copies its exact readable bytes
once through actual counted string constructor; empty returns new empty
owner without requiring a valid pointer. Append guarded against empty view
and uses genuine counted append. Actual existing three conversion sites and
one append migrated only. Preserve grammar, ordering, comments, indentation,
newlines, source token gap ownership and all actual behavior. No generic
constructor, public compatibility facade, host fallback or SDK/header count
change. Existing newlines expression retains its actual operations rather
than unrelated formatting rewrite.

Fixture directly uses the same production helper (not a duplicate):
empty/null+zero and one-past empty, NUL and high byte exact 5-byte copy,
caller/owner mutation independence, append five bytes, no-op empty append
retains owner storage, exact double newline+indent six-byte gap and same
adjacent-import append result. Native source/typed/physical link and actual
target42, count exact mmap/release pairs, same-source Strict refusal. Hosted
actual same helper target42 when authorized, not a Native product claim.
Then one genuine original formatter causal compile using matching actual
selected SDK and unchanged actual manifest flags, no link or selfhost claim
without actual evidence.

Isolated source/test/observer/doc; no canonical or actual execution prior
CP47 immutable/root release.

## Actual Native and hosted shared production helper gate

First actual Native ordinary and same-source hosted gates passed, raw
/evidence/S40/receipts/cxfmt-owned-view-native-maintenance. Actual matching
final CP47 CXC compile 1.309927741 s, 34248 B ELF/35 actual input identities,
5 actual helper use sites in original consumer (4 owning conversions and
one counted append). Internal cxclinker link 0.276093212 s, 6 objects/
366 relocations, validated 20480 B image. Actual target42 0.023494153 s,
5 mappings/5 exact releases, detached5 bytes, appended5 bytes and exact
6-byte formatting gap. Actual same-source Strict rc1 0.953619686 s, no
object. Genuine same-source host maintenance compile/link 0.637895365 s,
40784 B image; target42 0.032289275 s with identical byte observations,
no full product/PCH build and no Native claim for host.

One actual original required formatter ordinary compile current source
7702 B (prior7631 B), matching final CP47 selected SDK and original manifest
flags, advanced former line42 string(view) to line157:41-54 has_line_break
(layout.gaps[i]) no viable function for the call (owning string to borrowed
view conversion absent). Actual 2.189402306 s rc1, one Native CXC, no
connection/other process, object/link/target absent. Raw
/evidence/S40/receipts/cxfmt-module-imports-original-owned-view.
No complete original source or product, no self-bootstrap generation.
