# S40 G1 Cpp2 original final-newline counted read

Actual CP109 original Cpp2 source15664 B crossed guarded suffix
truncation, then rc1 source366:33..43 no viable function for call,
2.535595241 s, no object. Exact actual call
has_newline(out.gaps.back()) in style.final_newline short-circuit.
has_newline takes string_view by value, returns bool synchronously;
Layout.gaps is vector<string>, existing size t.size()+1 always
provides final gap. Use existing live-lvalue borrow_format_bytes
for exactly this owner-to-view call. Owner unmutated for synchronous
read; no retention; existing later own_format_bytes newline
assignment preserved. No extra include or generic conversion.
All original conditional/protection/token/format behavior unchanged.

Exact source boundary source15664 ->15685 B, one counted borrow;
observer extent adjusted and same actual CP101 retained matching
providers. One genuine original compile after authorization.
No module/helper/Hosted replay, no SDK changes/link/target/whole
Cpp2 formatter or Strict/ABI/self-bootstrap claim. Measurements pending.

Actual CP110 exact source boundary PASS15664 ->15685 B, one counted
borrow, identical guards and all other bytes, no compiler/link/target.
Raw /evidence/S40/receipts/cxfmt-cpp2-final-newline-borrow-source-boundary.
One actual same CP101 original Cpp2 compile crossed prior final
newline call and reached actual selected algorithm_primitives.hpp24:13
invalid operands to a comparison, rc1 after6.406658705 s. Actual
context note: leftType=const std::basic_string<char, std::char_traits<char>,
std::allocator<char>>, leftCategory=lvalue; rightType=const
std::basic_string_view<char, std::char_traits<char>>, rightCategory=lvalue.
One error and one context note, no object/accepted typed/dependency
facts, no link/target. Raw
/evidence/S40/receipts/cxfmt-cpp2-layout-matching-final-newline-borrow-cp110.
No prior replay, full product, Strict or complete ABI claim.
