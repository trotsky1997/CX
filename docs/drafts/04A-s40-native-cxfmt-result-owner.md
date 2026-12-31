# S40 G1 original formatter result ownership

Actual CP77 matching selected overflow_error runtime PASS; one genuine
original cxfmt.cpp ordinary Native compile15142 B crossed source120 to
source133:5-10 no viable assignment operator for the class object, rc1
2.632042864 s, no object/link/target. Raw
/evidence/S40/receipts/cxfmt-core-original-selected-overflow-error.

The actual format() receives a counted std::string_view and Result::text
owns a std::string. Two assignments copy that same source: the initial
result before any validation; and markdown failure before clearing edits
and returning. Express both using the existing directly included private
detail::own_format_bytes(source). The helper constructs owned counted bytes
without implicit view conversion, preserves NUL/high bytes and detaches
from source ownership, and safely handles empty extent. Do not move the
initial copy past validation or discard the original text on invalid UTF8,
NUL, range/style/size refusal or failed markdown. Preserve every header,
validation, diagnostic, edit, and other source byte. No new public owner
API, implicit assignment, or other replacement.

Exact source boundary checks two operations, prior Result and helper
identities, initial copy ordering, markdown failure clear/return, and all
other bytes. Existing actual helper and four hosted bounded formatter
targets retained without replay. One actual original core ordinary Native
causal matching immutable CP77 once authorized: report exact named strong
exports or first actual diagnostic; no link/target, Strict/full formatter
or self-bootstrap claim. Measurements pending.

Actual exact source boundary PASS, core15142 ->15194 B, both real
ownership calls only, initial copy before validation and markdown
failure clear/return unchanged; actual helper/Result/other source bytes
identical. Zero compiler/link/target actions in boundary. Raw
/evidence/S40/receipts/cxfmt-result-owner-boundary.
Actual sole original core compile matching immutable final CP77 crossed
source133 assignment to source136:109-111 undeclared name (std::max),
rc1 2.718494165 s, complete diagnostic, no object/link/target/fallback
or connect. Raw /evidence/S40/receipts/cxfmt-core-original-result-owner.
Prior helper/Hosted/direct tests retained without replay.
No full formatter, Strict or self-bootstrap claim.
