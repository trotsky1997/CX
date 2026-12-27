# S40 CP52 remove unused formatter layout cctype include

Actual CP51 original cxfmt_cpp.cpp (20424 B) one ordinary Native selected
compile rc1 2.077312871 s, preprocess src/cxfmt_cpp.cpp:4:2 missing
<cctype>, no object/link/target. Raw
/evidence/S40/receipts/cxfmt-cpp-original-selected.
Actual source audit found the include is the sole cctype occurrence.
Neither qualified nor unqualified byte classification or case-conversion calls
exist in this TU. Actual separate lexer cxfmt_lexer.cpp uses explicit
source-defined ASCII byte predicates and high-byte identifier checks, not a
ctype provider. No replacement header/API or semantic changes.

Remove only the dead 18-byte include, preserve every other byte of real
layout_cpp and actual lex_cpp caller; source boundary control compares
retained preimage and scans for actual ctype calls. Measured source size
20424 -> 20406 B; no runtime performance claim or format behavior change.
Existing original production observer --unit cpp-layout retry once after
actual scope release, on matching genuine SDK, with actual retained 938-TU
canonical plan/manifest, true first diagnosis or object+typed+dependencies.
No repeated module-imports compile, no fake layout/lexer, no link/target
until actual providers proven and root separately approves. No full
formatter/Strict or self-bootstrap claim.

Isolated source/test/doc only before CP51 exact immutable and push, no
canonical edits, compiler or target actions yet.

## Actual source boundary and original causal gate

Actual preimage/source boundary PASS, raw
/evidence/S40/receipts/cxfmt-unused-cctype-boundary/observation.json.
20424 -> 20406 bytes, exactly 18 include bytes removed, all other
source bytes identical, zero ctype calls before/after, real layout/lex
call unchanged. Zero compiler/link/target actions in boundary observer.
Actual subsequent sole original cxfmt_cpp.cpp ordinary Native compile
2.156183325 s rc1, crossed prior preprocessing at line4 to semantic
line267:12-17 no viable function for the call. Raw
/evidence/S40/receipts/cxfmt-cpp-original-no-cctype. No object, link,
target, host fallback or connect; genuine module-imports object remains
unchanged, not replayed. Original CPP layout still blocked.
