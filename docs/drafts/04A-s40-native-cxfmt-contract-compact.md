# S40 G1 Cpp2 canonical compact contract spacing

CP62 actual real existing contracts_and_inspect() failed idempotence on
checked:(in x:int)->int pre(x>0) post(x>0)={return inspect x {...};}
first output pre (x > 0) post (x > 0), second pre(x > 0) post(x > 0),
otherwise identical, second ok=1 edits=2. Raw
/evidence/S40/receipts/cxfmt-idempotence-diagnostic. Earlier flat-object,
inline, declarations and parameters predicates crossed, full gate failed.

Actual whole-document recognized inline path returned general Cpp2
layout before existing dedicated contract pass; multiline path applied
layout_cpp2_contracts, whose condition() emits compact opening gap.
Existing dedicated cxfmt_cpp2_contract_layout and
cxfmt_cpp2_function_contracts tests explicitly require compact Cpp2
pre(...)/post(...); older aggregate fixture expected spaced, incompatible
with those actual dedicated policies. Canonical compact Cpp2 policy is
retained (C++ dedicated separate spaced rule unchanged).
Apply same actual existing contract pass to the recognized whole-document
inline result before return; no new grammar or provider. Correct only
that conflicting aggregate expected fragment to the existing compact
contract, all other assertions, including exact idempotence, unchanged.
Dedicated fixture bytes unchanged.

One actual scoped Hosted/maintenance sequence: reuse 19 exact product
objects, recompile only current CP62 changed cxfmt_cpp.cpp and current
changed cxfmt_cpp2.cpp with genuine configured flags, then current aggregate
and three unchanged existing real dedicated Cpp2/C++ contract fixtures
using prior actual fixture flags and same current provider list. Each
independent fixture compile/link/target once. No baseline/replay or full
product rebuild, no Native/Strict claim. Measurements pending.


Actual targeted Hosted/maintenance CP63 PASS all four genuine current
fixture targets. Retained 19 product objects, 3734 exact audited dependency rows,
only two actual product sources recompiled. Exact actions:
- compile-cxfmt_cpp.cpp: rc0, 0.965524171 s, 250976 B
- compile-cxfmt_cpp2.cpp: rc0, 0.623871772 s, 208048 B
- compile-cpp2-contract-layout: rc0, 0.511589877 s, 115016 B
- link-cpp2-contract-layout: rc0, 1.802082110 s, 1112064 B
- target-cpp2-contract-layout: rc0, 0.015630028 s
- compile-cpp2-function-contracts: rc0, 0.398407151 s, 54200 B
- link-cpp2-function-contracts: rc0, 2.724735115 s, 1107160 B
- target-cpp2-function-contracts: rc0, 0.011025329 s
- compile-cpp-contract-layout: rc0, 0.479132026 s, 115568 B
- link-cpp-contract-layout: rc0, 1.589224842 s, 1116104 B
- target-cpp-contract-layout: rc0, 0.009114007 s
- compile-cpp2-layout: rc0, 0.504807742 s, 132744 B
- link-cpp2-layout: rc0, 1.831816432 s, 1126752 B
- target-cpp2-layout: rc0, 0.011237027 s
Raw /evidence/S40/receipts/cxfmt-contract-compact-maintenance.
Actual dedicated Cpp2 compact and C++ separate spaced contract controls
and actual aggregate cpp2-layout all returned 0 with assertions enabled.
This resolves the CP58-62 targeted Hosted role/flat/contract fixture
failures without replay or baseline; prior raw failures retained.
No full product build, ordinary Native formatter link, Strict or
self-bootstrap claim.
