# S05: Native simple function-template entity/instantiation dogfood (draft)

The scope is the supported closed scalar function-template substitution
and actual concrete body instantiation, not template constraints, concepts,
specialization definitions, constexpr evaluation, general template
metaprogramming, modules or later Core. Ordinary user commands
cx build --offline --json -j1 and cx run --offline run the actual final
S05 CX/CXCfronted artifacts, no explicit backend/safety override, standard
library include or third-party SDK.

Each of two genuine C++26 source TUs defines its own simple identity(T)
function template, selects the int concrete instance explicitly and by
deduction twice (one literal, one initialized local). The observable return
values must agree. The primary same-TU calls return 42 only after checking
all three values; the other TU has a separate namespace and independently
proved concrete int instance. Both actual Native ELF objects must be
present on the actual internal cxclinker command; no cross-TU external
function-call safety proof is claimed.

The new accepted current report policy is native-template-scope-v1, Native
backend, mode 1, fullStrict false, with all existing mandatory report counts.
Each real published accepted sidecar must show exactly one checked concrete
template instance for that one function template and at least three actual
checked selected-template calls; this establishes reuse of the same
concrete entity instead of silently treating one call check as three
unrelated bodies. It must have actual initialized functions, zero unsafe
grants/errors and positive selected-call proof. The source checks actual
returned values in the executable, not just reported candidate spelling.

Same-path source replacements distinguish:
- unknown explicitly supplied template type at line 5, ordinary Native
  frontend semantic rejection before a successful proof report;
- uninitialized scalar in a concrete explicitly instantiated body, genuine
  Native Strict CXN1003 at the template body return line 5;
- a runtime arithmetic operation on a parameter inside a selected concrete
  instance, which is unproved in this safety scope, CXN0001 at the actual
  template body line 4. A caller literal alone is not treated as a proof of
  arbitrary runtime arithmetic inside the instantiated function.

Each failed actual default CX run must have the real observed Native Strict
compiler invocation and exact caller diagnostic, no rejected generated object
or accepted published sidecar, no internal linker invocation, and no
stale application execution. None of the rejected sources is ever run.
The runner then restores the same source path and requires actual fresh
two-source compilation, internal link and application exit 42 again after
each failure. The frontend missing-type error is not claimed to have a
Native Strict report that was never emitted.

The runner measures compile/link/application invocation counts from the
same observed execve receipts and elapsed monotonic wall time including
the tracing, accepted builds/runs, failed attempts, recoveries and receipt
processing. These characterize actual work, not a separate performance
baseline or claimed optimization ratio. The pure runner unit tests
independently check scope, measured unique-instance/call evidence, precise
caller diagnostic and stale-execution gate; synthetic rows do not count as
the actual stage artifact acceptance.

Reproduce:
    python3 tests/s05_native_template_instance_unit.py
    python3 tests/s05_native_template_instance_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

The actual full independent stage dogfood passed; see its measured receipt
below. Earlier S01–S04 regression inputs
stay as their historical source fixtures; their current runners require
the sole new scope/report shape. No older scope fallback is retained.

Primary C++ working-draft references for function call deduction, explicit
template argument specification and the instantiation distinction:
- https://timsong-cpp.github.io/cppwp/temp.deduct.call
- https://timsong-cpp.github.io/cppwp/temp.arg.explicit
- https://timsong-cpp.github.io/cppwp/temp.inst

## Final actual S05 receipt

The independent runner exited zero on the final real Native stage artifacts.
The two actual Native source files each compiled to a distinct ELF object,
the real internal cxclinker linked them, and actual program execution
returned 42. Each published accepted native-template-scope-v1 report measured
templateInstanceChecks=1, templateInstanceReuses=2, templateCallChecks=3,
typeIdentityChecks=174, lookupIdentityChecks=9, conversionChecks=20,
selectedCallChecks=3, functions=2, initializedFunctions=2, errors=0 and
unsafe=0. These are the actual measured proof counters for the same single
concrete body reused twice, not three guessed independent instances.
The function calls are closed in each TU; no external-TU call proof is claimed.

The same a.cpp path was replaced three times:
- missing explicit template type: actual ordinary Native frontend undeclared
  name error at 5:21, not a reconstructed safety report;
- instantiated uninitialized value: real CXN1003 at template body 5:12;
- instantiated unproved runtime arithmetic: real CXN0001 at template body 4:12.

Each actual checked compiler invocation rejected, with no generated object
or accepted sidecar, no link and no stale application execution. Each recovery
restored the original source, rebuilt/linked and returned 42. The actual
same-run receipt counted 16 Native compile invocations, 5 internal link
invocations and 4 app executions. The complete measured runner monotonic wall
time was 3.747178757 seconds including the trace, successful operations,
failures and recoveries; this is workflow time, not an isolated compilation
benchmark or an optimization comparison. The pure receipt unit checks had
already passed 21/21. This establishes only the current template scope.
