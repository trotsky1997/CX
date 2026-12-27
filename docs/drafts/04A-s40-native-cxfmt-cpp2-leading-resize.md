# S40 G1 Cpp2 original bounded leading-gap truncation

Actual CP108 selected CP101 original Cpp2 source15663 B crossed the
counted initial gap write, then rc1 source344:25..29 no member of that
name, 3.043032239 s, no object. Exact call:
leading.erase(last + 1);
leading is actual vector<string> gap; last = leading.rfind LF,
inside last != string::npos guard. Actual CP101 selected owned char
string offers resize(size_type,char) and not erase; genuine rfind(char)
returns match within owner extent, so last+1<=size and no overflow.
Actual owned_char_storage::try_resize shrink path does not reserve,
allocate or fill; it updates size and trailing NUL, retaining original
prefix/owner/capacity. Terminal LF yields no truncation.

Replace only erase suffix with resize(last + 1). Preserve actual
LF/CRLF/blank-line prefix, guard, subsequent indentation, owners and
all other source bytes. Exact boundary source15663 ->15664 B;
observer extent updated. Same prior immutable CP101 selected receipts,
one actual causal original compile after authorization. No generic
erase/SDK change, no other conversion or earlier module/helper replay,
no link/target/full Cpp2 ABI/Strict claim. Measurements pending.

Actual CP109 exact source boundary PASS15663 ->15664 B, sole bounded
truncation, non-npos guard and other bytes identical; no compiler,
link or target from boundary. Raw
/evidence/S40/receipts/cxfmt-cpp2-leading-resize-source-boundary.
One actual same CP101 original Cpp2 compile crossed prior missing
erase member and reached source366:33..43 no viable function for
call, rc1 after2.535595241 s, single semantic diagnostic, no object
or accepted typed/dependency facts, no link/target. Raw
/evidence/S40/receipts/cxfmt-cpp2-layout-matching-leading-resize-cp109.
Six retained matching actual objects unchanged; Cpp2 remains refused,
no prior replay or whole compiler/formatter/Strict claim.
