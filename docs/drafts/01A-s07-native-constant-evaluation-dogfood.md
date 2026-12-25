# S07: Native constant evaluation in actual default CX (draft)

The stage covers scoped scalar constexpr/consteval proof, not a general
symbolic runtime overflow proof, optimization of arbitrary expressions,
later IR/SDK, Core/stdlib or complete C++ constant-evaluation support.
Ordinary user commands cx build --offline --json -j1 and cx run --offline
use the real stage CX/CXCfronted, no explicit backend/safety override,
standard-library include or third-party SDK.

The primary source defines a closed scalar consteval fixed() that actually
evaluates 41+1. It initializes a constexpr value with the immediate result,
then a second constexpr value via a scalar constexpr identity. It also
calls the same safe identity in ordinary runtime context and verifies
all three observed values equal 42. The second independent source uses
the same structure with 10+1 yielding 11, and contributes a genuine
Native object to the real internal link; the primary does not use an
unproved cross-TU external call. The constexpr identity body is valid for
its entire scalar runtime domain; no generic runtime addition is excused
merely because a caller passes a particular literal.

Each real accepted sidecar must use native-constant-scope-v1, Native
backend mode 1, fullStrict false, accepted summary with zero errors and
unsafe grants, actual initialized functions, all earlier mandatory
unsigned counters and positive constantValueChecks and constantCallChecks.
Both actual Native object paths must occur in the actual internal linker
invocation, and the observed program exits 42. An older named scope or
clean report lacking actual constant proof checks is not a pass.

The three same-path failing a.cpp replacements distinguish:
- calling an immediate consteval function with a runtime parameter, a
  genuine ordinary Native frontend semantic failure at line 4;
- signed overflow in a mandatory constexpr initializer, actual
  constant-expression frontend failure at line 3:27, `an arithmetic
  operation with an undefined result` (the observed native diagnostic);
- a generic runtime-capable constexpr function adds one to an arbitrary
  signed parameter and is called with a known literal. The current
  scoped proof must decline the unproved runtime body at line 3 CXN0001;
  proving one constant caller does not license arbitrary runtime calls.

All three real negative compiler invocations must produce the expected
actual caller/body diagnostic and no rejected object, accepted sidecar,
internal link or stale app execution. The same source is restored after
each rejection and actually rebuilt/relinked/executed with exit 42.
Frontend errors are not claimed as fabricated accepted/rejected Strict
proof reports. No negative artifact is run.

The same actual process tree receipts preserve real Native compile/link/app
invocation counts and all emitted safety proof counters. Runner monotonic
elapsedSeconds measures the entire fixture including traces, valid runs,
failures, recoveries and receipt processing; this is not an isolated speed
baseline or claimed optimization gain. The separate runner unit checks
exercise scope/proof-count conditions and exact negative/stale-execution
detection with synthetic receipts; these cannot establish actual execution.

Reproduce:
    python3 tests/s07_native_constant_evaluation_unit.py
    python3 tests/s07_native_constant_evaluation_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual final default Native Strict workflow passed (runner exit 0).
Both independently compiled TUs reported mode 1, accepted=true and zero
unsafe/errors; each recorded constantValueChecks=3, constantCallChecks=2,
typeIdentityChecks=190, lookupIdentityChecks=10, conversionChecks=19,
selectedCallChecks=3, functions=2, sourceFunctionsChecked=2 and runtime
coverage of both functions. Real Native internal linking and execution
returned 42; no cross-TU call is claimed. After replacing a.cpp on the
same project path, the actual compiler rejected runtime immediate invocation
at 4:12; mandatory signed overflow at 3:27 with `an arithmetic operation
with an undefined result`; and the unproved runtime-capable arithmetic at
3:12 CXN0001. The first two are ordinary frontend semantic failures, not
claimed Strict reports. Each rejection had no rejected object or accepted
sidecar, no internal link and no stale app execution; restoring the source
actually rebuilt, linked and returned 42 every time. The independent
runner initially encountered an assertion mismatch for the genuine overflow
diagnostic; the tightened exact source/column/text guard and wrong-column,
wrong-message tests passed all four targeted pure harness units before the
same production artifacts were used for the successful whole workflow.
Observed process-tree totals: 16 Native compile invocations, five internal
link invocations and four app invocations. Real runner elapsedSeconds was
3.760378292 seconds including tracing, valid and rejected builds, successful
restorations and receipt processing, not an isolated performance baseline.
The current safety scope remains partial (`fullStrict=false`).

Existing S01–S06 regression source fixtures
retain their tested behavior; current consumers expect the sole new scope
and mandatory counters. No earlier-scope fallback.

Primary C++ working-draft references for constexpr, immediate functions
and mandatory constant expressions vs unproved runtime arithmetic:
- https://timsong-cpp.github.io/cppwp/dcl.constexpr
- https://timsong-cpp.github.io/cppwp/expr.const
- https://timsong-cpp.github.io/cppwp/expr.pre
