# S40 G1 actual formatter counted apply_edits append

CP75 actual original core matching CP74 crossed std::move to source100:9-14
no viable function for call output.append(source.substr(...)), one ordinary
Native compile2.664338610 s rc1, source15066 B, no object/link/target.
Raw /evidence/S40/receipts/cxfmt-core-original-direct-utility.
The actual apply_edits function has two such calls: untouched source
between ordered edits and final source suffix. Both pass borrowed counted
string_view to real owning std::string; selected owner does not admit
implicit view append.

Express exact two calls with existing private detail::append_format_bytes,
include its genuine owner directly. The helper skips empty extent,
otherwise appends counted live bytes including NUL/high. Preserve prior
ordering/disjoint/range/UTF-8 boundary validation and same typed throw,
replacement append, previous pointer update and all other source bytes.
No implicit generic string conversion or API/lifetime/exception changes.
Existing actual helper/count-diff/Hosted evidence retained without replay.

Exact source boundary verifies one include, two calls, unchanged original
validation/replacement order and real helper. One actual original core
causal matching immutable CP75 after authorization, exact real exports if
accepted or first new diagnostic. No replay, link/target/full formatter/
Strict or self-bootstrap claim. Measurements pending.


Actual source boundary PASS, original core15066 ->15142 B, one
direct helper include, two exact counted appends, unchanged validation/
replacement order/helper/all other bytes. Zero compiler/link/target
boundary. Raw /evidence/S40/receipts/cxfmt-apply-edits-counted-boundary.
Actual sole original ordinary Native core compile matching immutable
CP75 crossed append to source120:19-21 undeclared name
(std::overflow_error), 2.745756683 s rc1, complete real diagnostic.
No original object/link/target/fallback/connect. Raw
/evidence/S40/receipts/cxfmt-core-original-apply-edits-counted.
No prior helper/Hosted/Native replay, no full formatter or self-bootstrap
claim.
