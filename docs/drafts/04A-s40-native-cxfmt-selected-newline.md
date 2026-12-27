# S40 G1 formatter static-literal newline view

Actual CP80 original core ordinary Native compile15263 B matching final
CP79 crossed erase_if to source175:48-53 no viable layout_toml call,
rc1 2.813947086 s; no object/link/target. Raw
/evidence/S40/receipts/cxfmt-core-original-edit-compaction.
The only selected_newline caller passes its returned owning std::string
to nine existing std::string_view consumers. The selector never returns
source bytes: explicit LF or CRLF, otherwise first LF preceded by CR
selects CRLF, all else LF. All three return expressions select literals.

Move exactly that private selector into the real private header and
return std::string_view of static-lifetime literals. Keep its entire
selection body, source first-LF rules, caller and nine actual view
consumer declarations/argument expressions unchanged except helper
qualification. No dangling view of source, no materialized newline
owner, no implicit generic conversion, allocation or SDK addition.
Real direct Native tests same helper on LF, CRLF, CR-only, empty,
mixed/first-LF, counted NUL/high and explicit modes, live mutable source
mutation with retained literal view; target42 and zero physical
mmap/munmap/brk, no output. Source boundary exact preimages and nine
view declarations; one actual original core causal matching immutable
CP80 once direct passes. No old tests replayed, full formatter,
Strict or self-bootstrap claim. Measurements pending.

Actual exact source boundary PASS, core15263 ->14999 B, same selection
body, nine existing view consumers checked, all other bytes unchanged.
Direct same production private selector three actual Native actions
matching final CP80 PASS: compile3.455966279 s, ELF36880 B/52 real
inputs, accepted ordinary typed; internal link2.175998145 s,
10 objects/1397 relocations/36976 B validated image, target42
.042620108 s. All 17 requested controls and retained static-literal
detachment pass; zero mmap/munmap/brk, no stdout/stderr. Raw
/evidence/S40/receipts/cxfmt-selected-newline-native.
One genuine original core14999 B matching CP80 compile crossed the
newline layout call to source192:26-36 no viable function for call,
rc1 4.329364410 s, no object/link/target/fallback/connect. Raw
/evidence/S40/receipts/cxfmt-core-original-selected-newline.
No prior replay, full formatter/Strict/self-bootstrap claim.
