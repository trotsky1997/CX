# S03 Native type/name identity in actual default CX project (draft)

The stage is canonical type representation and name lookup, not general
conversion, overload resolution, modules, templates or later Core runtime.
The real source-only CX package has two C++26 translation units and zero
stdlib/third-party includes. Ordinary user commands are cx build --offline
--json -j1 and cx run --offline; the actual Native stage CX/CXC executables
are supplied by the sole stage build, without explicit backend/safety flags
on user commands.

Each TU defines a namespace and a same-int type alias, selects it with a
namespace alias, and uses the aliased type and a closed same-TU direct call.
A nested lexical block shadows both the type-alias spelling and the local
object name with the same scalar type. It checks the inner value, then the
separate outer value, before returning. The primary main really returns 42;
the independent source has its own corresponding function and is compiled
and linked but is not called from the primary TU. Thus the fixture checks
actual same-TU selected declarations and independent Native simple-object
linkage, not cross-TU call proof or overload/conversion semantics.

Every actual Native Strict accepted sidecar must match the new
native-types-scope-v1 policy, Native backend and mode 1, fullStrict false,
accepted summary with zero errors and unsafe grants, actual initialized
functions and mandatory reference counters. Actual typeIdentityChecks and
lookupIdentityChecks must both be greater than zero for each source. Both
real ELF object paths must occur in the actual in-process linker invocation;
the actual executed output must return 42. Do not accept an older scalar or
borrow-only scoped report. Prior S01/S02 fixtures remain their original
source regressions with the current scope and mandatory report shape; their
historical release evidence is untouched.

Three actual replacements at the same a.cpp path distinguish:
- unknown value name at source line 6, a Native frontend semantic rejection;
- unknown qualified type at source line 5, a Native frontend semantic
  rejection;
- uninitialized local using a valid type alias, a precise Native Strict
  CXN1003 rejection at source line 6.

The two frontend failures are not safety proof receipts and may have no
Native Strict summary because name/type resolution failed before that phase.
The actual forwarded diagnostics must be source-located name/type lookup
errors, never generic syntax/header/driver failures. The third must be the
real caller-specific Strict diagnostic. All three must show an actual
observed Native Strict invocation; no rejected object or accepted published
sidecar, no link, no stale program execution. Restore original a.cpp after
each and require actual fresh compile, internal link and runtime exit 42.
No erroneous source is ever executed.

The separate pure runner unit checks validate diagnostic binding, new scope
and nonzero identity metrics, and stale-execution detection; unit tests do
not replace the sole actual stage-compiled acceptance.

Reproduce:
    python3 tests/s03_native_type_lookup_unit.py
    python3 tests/s03_native_type_lookup_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

The complete real whole-project acceptance has passed on the final stage
artifacts; see the measured receipt below.

Primary working-draft references: namespace aliases nominate an existing
namespace, qualified lookup searches its nominated context, and alias
declarations do not introduce a distinct underlying type.
- https://timsong-cpp.github.io/cppwp/namespace.alias
- https://timsong-cpp.github.io/cppwp/basic.lookup.qual
- https://timsong-cpp.github.io/cppwp/dcl.typedef

## Final actual S03 receipt

The independent actual CX runner exited zero. Both real Native source TUs
compiled to distinct ELF objects, were linked by the actual internal
cxclinker, and the application executed with exit 42. The accepted
published report for each TU recorded mode 1, typeIdentityChecks=41,
lookupIdentityChecks=8, functions=2, initializedFunctions=2, errors=0 and
unsafe=0. These are measured checks on the two actual TUs, not a speed
baseline or general proof. The same-TU closed call was actually exercised;
no cross-TU external-call proof is claimed.

Three replacements of the same a.cpp source path each caused a genuinely
observed Native Strict compiler invocation:
- Missing value name: frontend diagnostic a.cpp:6:12, undeclared name.
- Missing qualified type: frontend diagnostic a.cpp:5:5, undeclared name.
- Uninitialized valid alias: actual Native Strict CXN1003, a.cpp:6:12.

The first two are ordinary Native frontend name/type semantic failures
before a successful safety proof, not fabricated Strict report rejections.
For each of the three observed failures, the rejected object and accepted
published sidecar were absent, no linker was invoked and no stale program
was executed. Each subsequent restoration rebuilt, linked and actually ran
with exit 42. This is the measured current scope; no claim is made about
conversion or overload resolution, full Strict, or later Core modules.
