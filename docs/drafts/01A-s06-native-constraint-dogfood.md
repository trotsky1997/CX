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

Actual shared stage run is pending. Earlier S01–S05 source fixtures remain
historical regression inputs; their current consumers validate the sole
new scope/report shape and do not retain older compatibility acceptance.

Primary C++ draft references: constraint satisfaction, ordering by
constraints and actual explicit specialization declarations:
- https://timsong-cpp.github.io/cppwp/temp.constr
- https://timsong-cpp.github.io/cppwp/temp.constr.order
- https://timsong-cpp.github.io/cppwp/temp.expl.spec
