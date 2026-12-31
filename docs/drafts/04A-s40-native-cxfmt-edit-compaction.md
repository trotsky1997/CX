# S40 G1 formatter concrete Edit stable compaction

CP79 actual original core15199 B crossed diagnostic max to source168:13-15
undeclared std::erase_if, rc1 4.052075880 s; no object/link/target. Raw
/evidence/S40/receipts/cxfmt-core-original-diagnostic-max.
The actual two std::erase_if operations only: markdown.edits filters
outside requested expanded bounds, and preprocessor directives exclude
an indentation insertion at the half-open end. Both own std::vector<Edit>
with ByteRange and counted owned std::string, both ignore removal count.
The selected algorithm exports remove(value), not remove_if; vector
already owns real tail erase and nonthrowing move lifetimes.

Private concrete Edit vector role evaluates the same read-only removal
predicate exactly once per original element in original order. A kept
element moves only into a distinct earlier hole. No self-move, extra
owner, allocation, reference retention, or unstable ordering. Erase the
tail exactly once only when removed (nonempty, valid in-own extent).
Same two actual predicate expressions unchanged, including equality at
half-open range end. No generic selected API or other formatter changes.

Direct actual Native fixture exercises the real Edit type and new role,
empty/all/none/mixed, duplicate positions, NUL/high bytes, both real
predicates, original predicate call order and count, capacity/storage,
retained byte-owner address identities. Actual selected output markers
bound five phases, trace requires zero mapping during compaction and
matching physical maps/releases overall. No abstract alloc inference.
Exact source boundary checks only one include and two call-name changes,
public Edit unchanged; one actual original core causal if direct passes,
matching immutable CP79, no replay, no full formatter or Strict claim.
Measurements pending.

Actual exact source boundary PASS, core15199 ->15263 B, one direct
private role include and two unchanged predicates; public Edit and
all other core bytes identical. Actual direct Native three actions
matching immutable final CP79 PASS: compile2.314769947 s, ELF60368 B/
54 real inputs, accepted ordinary typed facts; internal link1.162612411 s,
17 objects/1993 relocations/65920 B validated image; target42
.068865437 s. Five actual marked compaction phases, 15 original
ordered predicate calls, all real owner identity/duplicate/byte/storage
and capacity checks pass. Zero mmap during compaction, seven true
releases in marked phases, 15 exact address/extent matched maps and
releases total (1461 requested mapped B), no brk/stderr. Ten exact
stdout marker bytes, no other target output. Raw
/evidence/S40/receipts/cxfmt-edit-compaction-native.
One actual original core15263 B ordinary Native compile matching
CP79 crossed erase_if at source168 to source175:48-53 no viable
function for the call, rc1 2.813947086 s, complete diagnostic and
no object/link/target/fallback or connect. Raw
/evidence/S40/receipts/cxfmt-core-original-edit-compaction.
No prior replay/full formatter/Strict/self-bootstrap claim.
