# S40 G1 actual layout counted protected and tail gap ownership

CP60 actual matching rfind selected SDK original cxfmt_cpp.cpp compile
advanced to source355:28 no viable assignment operator for class object
(gap = old). Actual ordinary Native compile 2.345360131 s rc1,
no object/link/target. Raw /evidence/S40/receipts/cxfmt-cpp-original-selected-rfind-char.

Actual old = gap_at(...) is a counted std::string_view; gap is an owning
std::string. Same concrete assignment at three existing EOF branches
(physical lines403/404 tail and405 newline). Express just these four
RHS ownership conversions using the existing genuine own_format_bytes
private helper. The helper returns empty without reading bytes and otherwise
owns exact counted bytes, including NUL and high byte. No implicit
string-view assignment/constructor, no new API or include. Branch predicates,
protected/EOF/directive/newline behavior, move-to-output, column advance and
all other source bytes unchanged. No new scope of borrow or allocator
behavior. Earlier real Native/Hosted owner helper evidence retained
/evidence/S40/receipts/cxfmt-owned-view-native-maintenance, no duplicate
helper gate now.

Exact source boundary checks the four individual replacements, all other
bytes, existing unchanged helper and advance call. One causal original
ordinary Native compile only after appropriate matching SDK and root
authorization. No mock, link/target before source accepted or full formatter
claim. Separate actual Hosted role gate currently incomplete. Measurements
pending.


Actual source boundary PASS, original 20834 -> 20906 B, four exact
ownership calls, existing helper/branch predicates/column advance and all
other bytes identical; zero compile/link/target in boundary. Raw
/evidence/S40/receipts/cxfmt-counted-gap-boundary/observation.json.
Actual sole original ordinary Native compile matching CP61 selected SDK
2.117383691 s rc1: cxfmt_cpp.cpp:357:21 no member of that name
(old.starts_with), prior355 assignment crossed. No original object/link/
target/fallback/connect. Raw /evidence/S40/receipts/cxfmt-cpp-original-counted-gap.
Earlier CP62 diagnostic ran before these source edits, so its retained
actual Hosted objects were valid for that scope. No replay or full
formatter acceptance.
