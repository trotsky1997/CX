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

Real whole-project execution is pending; do not check this stage leaf based
on the source or unit harness alone.

Primary working-draft references: namespace aliases nominate an existing
namespace, qualified lookup searches its nominated context, and alias
declarations do not introduce a distinct underlying type.
- https://timsong-cpp.github.io/cppwp/namespace.alias
- https://timsong-cpp.github.io/cppwp/basic.lookup.qual
- https://timsong-cpp.github.io/cppwp/dcl.typedef
