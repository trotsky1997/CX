# S40 G1 original formatter gap borrow and Edit ownership

Actual CP81 original formatter core14999 B matching final CP80 crossed
selected newline call to source192:26-36 no viable function for the call,
rc1 4.329364410 s, no object/link/target. Raw
/evidence/S40/receipts/cxfmt-core-original-selected-newline.

Real Layout::gaps owns std::vector<std::string>, the loop implicitly
initialized a counted replacement view from one owned lvalue. The loop
trims identical prefix/suffix against source then constructs a real
Edit::replacement std::string from the counted substring. Same local
read-to-owned-edit path: use existing detail::borrow_format_bytes on
layout.gaps[i] and detail::own_format_bytes on precisely the existing
trimmed replacement substring. No mutation/reallocation of layout.gaps
within borrow scope; no borrowed view escapes; actual replacement
ownership detached before edit publication. Existing helpers already
verified empty/NUL/high/count/lvalue semantics. Preserve all comparison,
trim, range/filter, move and loop/update logic, all other source/headers,
no new API/SDK or implicit conversion.

Exact source boundary checks the two actual substitutions, unchanged
owner types/helper and unchanged local path. One genuine original core
ordinary Native causal compile on immutable CP81 after authorization,
actual named strong exports if accepted or first exact diagnostic.
No prior helper or Hosted tests replay, no link/target or full formatter/
Strict/self-bootstrap claim. Measurements pending.

Actual exact source boundary PASS, core14999 ->15041 B, one live gap
borrow and one counted owned substring, existing helper/Layout/Edit
identities and all other source bytes unchanged; zero compiler/link/
target boundary actions. Raw
/evidence/S40/receipts/cxfmt-gap-edit-owner-boundary.
Genuine sole original core ordinary Native compile matching final
immutable CP81 crossed source192/199 to source213:24-40 no viable
function for call, rc1 2.617808714 s, complete real diagnostic,
no object/link/target/fallback/connect. Raw
/evidence/S40/receipts/cxfmt-core-original-gap-edit-owner.
No prior replay/full formatter/Strict/self-bootstrap claim.
