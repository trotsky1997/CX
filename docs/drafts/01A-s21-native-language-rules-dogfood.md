# S21 current Native language rule closure independent dogfood (draft)

The actual standalone local C++26 package is built and run through
canonical default CX Native Strict with the current installed SDK.
The current language rule policy adds mandatory
native-language-rules-v1 to the existing partial Strict report; it
does not claim universal safety. The program creates a direct
exclusive lexical loan of an initialized mutable scalar, changes the
value through that loan, observes the changed value, exits the
written scope, changes the owner directly and then creates two
shared read-only lexical loans. Both observe the new actual value
42. The scope of the shared loans ends before the owner is read
again. The direct scalar function computes 84 divided by a positive
runtime argument under the actual branch guard; a separate checked
shift uses a known count and observes 42. The real application must
internally link and execute to return 42. This is a physical Native
code/proof test, not a source-only assertion about alias or range names.

The independent observation checks actual mandatory policy and
producer work, including integerRuleFunctions, integerRuleChecks,
integerRuleProved, integerRuleWorkSteps, integerRuleStateCells,
sharedLoanChecks, exclusiveLoanChecks, lexicalLoanEnds and
mutableAliasWrites. Every accepted integer rule check is proved.
This test requires actual shared/exclusive loans, scope exits and
assignment through the admitted exclusive alias; prior safety,
machine/ABI and real internal link/image proofs remain required.
General pointer access, dynamic aliasing, unrestricted NLL or
interprocedural mutable borrowing are not inferred.

Ten in-place source updates exercise independent current language
rules, not user-defined fake safety metadata. Overlapping exclusive
loans (CX2001), direct owner mutation while shared loan is active
(CX2008), actual raw pointer dereference (CX1003), and unknown checked
callee (CXN0001) must be rejected. The six arithmetic cases cover
definite zero divisor (CX3004), unproved runtime divisor (CX3005),
definite invalid shift (CX3006), unproved runtime shift (CX3007),
definite signed overflow (CX3009), and unproved signed arithmetic
(CX3008). All diagnostics must be actual exact case-bound source
sites and codes in the original rejected safety evidence and CX
structured diagnostic view. Rejected objects and accepted safety
sidecars are absent, no linking or stale executable invocation is
observed, and previous valid application bytes remain unchanged.
Each same-path restore executes the original actual Native program
to 42. Unknown is not an accepted proof.

The inherited actual report guards are migrated to require the
current rule policy and counters; pure synthetic receipt unit shapes
are updated without labeling them runtime evidence. The earlier
mutable-owner fixture now rejects the actual mutation while a shared
loan is live rather than an obsolete unsupported reference rule.
Earlier unproved arithmetic recipes consume the current integer rule
diagnostic instead of attributing a proved/unknown operation to an
unsupported generic frontend. Historical release receipts remain
unchanged. Tests cover the same effective behavior with current
producer semantics, not a compatibility shim.

The pure local units check exact rule policy, counter consistency,
trace route and refused code/site. Actual workflow records
producer proof work, process counts and monotonic elapsed time;
there is no separate compiler baseline, speedup claim or
execution of refused source.

Actual shared final compiler/CX run pending.
Reproduce:
    python3 tests/s21_native_rule_closure_unit.py
    python3 tests/s21_native_rule_closure_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/basic.life
- https://eel.is/c%2B%2Bdraft/dcl.init.ref
- https://eel.is/c%2B%2Bdraft/expr.unary.op
- https://eel.is/c%2B%2Bdraft/expr.mul
- https://eel.is/c%2B%2Bdraft/expr.shift

No later module-specific safety rules or S22+ work is claimed.
