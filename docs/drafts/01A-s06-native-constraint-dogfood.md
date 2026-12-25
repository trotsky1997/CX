# S06: Native selected constraints and specialization actual default CX (draft)

The current scope is supported Concepts/constraints and selected scalar
specialization, not arbitrary constexpr execution, classes/templates of
later Core, or general compile-time programming. Ordinary user commands
cx build --offline --json -j1 and cx run --offline use the actual final
stage CX/CXCfronted executables; the minimal C++26 package has no stdlib
or third-party includes and no user-facing backend/safety flags.

Each of two genuine source TUs defines a simple named IntSized concept
using only the compile-time sizeof equality necessary for constraint
satisfaction. It invokes a constrained select function on the admitted
int argument via deduction and explicit arguments. The primary choose
template returns its argument; the explicit int specialization returns a
different observable value (42 in main and 11 in the other TU).
The user executable checks both constrained results and the distinct
specialization result. This is evidence of the actually selected source
body, not merely seeing template<> tokens or names. Both independent Native
object paths must be presented to the real internal cxclinker; callers
stay closed in each TU, with no cross-TU external call proof claimed.

Each genuine accepted per-object report must show native-constraint-scope-v1,
CXCfronted Native, mode 1, fullStrict false, complete accepted initialized
functions, zero errors/unsafe, all earlier mandatory type/lookup/conversion/
template counters, and positive constraintSelectionChecks and
specializationChecks. A prior template-only report does not prove
constraint selection or the actual specialization.

Three same-project updates replace a.cpp at the same path:
- select(true) where IntSized is unsatisfied, a real frontend rejection at
  line 5 (not an accepted or fabricated Strict report);
- two distinct satisfied named constraints with no subsumption relation,
  ambiguous select(7) at source line 7. Actual frontend semantic rejection
  is mandatory; a duplicate declaration or irrelevant malformed source
  error is not a successful ambiguity test;
- the selected explicit int specialization has an uninitialized local
  return expression, genuine Native Strict CXN1003 at its body line 5.
  Proving a primary template or the satisfied constraint is not sufficient
  to accept an unsafe selected body.

Each observed actual failing compiler invocation must have the exact
caller/body diagnostic and no rejected generated object, accepted sidecar,
link invocation or execution of the previous/alternate package app.
The runner restores the original same-path source after each refusal and
demands actual fresh two-source compilation with accepted evidence,
internal linker execution, and app exit 42. Neither erroneous candidate nor
unproved specialization is ever executed.

The process instrumentation retains actual execve receipts, stable
accepted sidecars and caller diagnostics. Work counts (Native compile,
internal link, app invocations) and monotonic whole-run elapsed time are
measured from this same acceptance run, including its deliberate failures
and recoveries; not a separate speed baseline or claimed improvement.
The pure receipt-unit tests cover new scope, actual constraint/specialization
counter conditions, diagnostic binding and stale-exec detection. They do not
establish real user program acceptance.

Reproduce:
    python3 tests/s06_native_constraint_unit.py
    python3 tests/s06_native_constraint_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

The final actual independent stage runner passed; see measured receipt below.
Earlier S01–S05 source fixtures remain
historical regression inputs; their current consumers validate the sole
new scope/report shape and do not retain older compatibility acceptance.

Primary C++ draft references: constraint satisfaction, ordering by
constraints and actual explicit specialization declarations:
- https://timsong-cpp.github.io/cppwp/temp.constr
- https://timsong-cpp.github.io/cppwp/temp.constr.order
- https://timsong-cpp.github.io/cppwp/temp.expl.spec

## Final actual S06 receipt

The real independent runner exited zero on the final Native stage artifacts.
Both genuine Native sources compiled to distinct objects, the actual
internal cxclinker linked them and the user application ran with exit 42.
Each accepted native-constraint-scope-v1 report measured
constraintSelectionChecks=2, specializationChecks=1,
templateInstanceChecks=1, templateInstanceReuses=1, templateCallChecks=2,
typeIdentityChecks=190, lookupIdentityChecks=10, conversionChecks=21,
selectedCallChecks=3, functions=3, errors=0 and unsafe=0. Thus actual
constrained selection and the distinct selected explicit specialization
body were both exercised, with no cross-TU external call claim.

At the same a.cpp path, the real unsatisfied constraint produced the
ordinary Native frontend no-viable-function diagnostic at 5:12, the
ambiguous constrained selection produced its ordinary frontend diagnostic
at 7:12, and the unsafe selected explicit specialization produced the
genuine Native Strict CXN1003 diagnostic at 5:12. The first two frontend
failures are not fabricated Strict proof reports. All three actual failing
compiler invocations produced no object, no accepted sidecar, no link and
no stale app execution. Each restoration actually recompiled, linked and
executed with exit 42.

The same observed workflow counted 16 Native compile invocations, 5 internal
link invocations and 4 app executions. Whole runner monotonic elapsed time
was 4.166856483963784 seconds including tracing, deliberate failures and
recoveries; this is measured workflow time, not an independent compiler
benchmark or a claimed optimization ratio. The existing pure receipt unit
checks were 25/25. This completes the scoped S06 constrained selection and
explicit specialization user fixture only.
