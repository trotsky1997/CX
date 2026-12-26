# S19 independent Native typed facts and production diagnostic dogfood (draft)

A real standalone Strict C++26 CX project uses the installed SDK,
one actual quoted local header, and the actual installed cstdint/stdint.h
header closure. Its source aliases the SDK scalar type, declares two
distinct overloads of select_count, and uses a const local owner and
lexically bound const reference. The actual program invokes the two
selected overloads and checks 42 and 17. It does not need general
interprocedural safety or later analyzer infrastructure.

The canonical public action explicitly requests
`cx build --offline --typed-facts --diagnostic-facts --json`.
Trace the one actual Native CXC compile with each requested producer
switch, exactly the selected SDK and fresh output. The two report
objects are original producer data in the corresponding CX unit
rather than text heuristics or the older LowIR compile-facts route.
Independently check observed source, target, edition, safety scope,
actual dependency paths, referential integrity of emitted type/entity
identities, real conversion and direct-call rows, and producer
walk/row counts. The two distinct selected overload identities
actually carry int and bool parameter type identities and have
source locations on the two writes. The reference alias binds a
separate entity and reference type with the actual const owner type;
no name-based fabricated type or absent body implication is allowed.

The unrequested public CX build must contain neither report nor
report-request flags. An additional single direct actual Native
compiler invocation with explicit statistics and no report request
observes requested=0 and zero traversal/type/entity work, not a time
benchmark. All accepted or refused user actions have actual monotonic
durations and actual compile/report/link/execute counts, no inferred
work counts or performance baseline.

Two controlled changed sources at the same path test actual frontend
undeclared-name production error and actual Strict CXN1003 uninitialized
scalar read. Each explicit structured diagnostic report carries its
actual source point, producer stage, message, original code (null for the
ordinary frontend error) and only real available written-token range.
Neither failed action publishes the new object or accepted safety
sidecar, links, or executes stale output. The previous valid app bytes
are unchanged and each restored actual CX run returns 42. No accepted
typed facts may be inferred from a rejected compile.

A separate genuine local module workspace uses the admitted S18
explicit ordinary-module route; repeated actual BMI import and two
exported calls verify 42 and 17. The provider action retains its
independent S17 Strict provider proof; new opt-in fact requests apply
to the real ordinary importer, not an unsupported provider view.
Validate actual BMI dependency, typed imported entity identity, the two
selected calls and absence of the private name/defined imported body.
Only the real importer unit carries its original facts. Ordinary module
import does not manufacture a Strict body-safety proof. Its subsequent
actual unrequested CX run returns 42.

Pure unit tests cover exact report flags and no-report absence, producer
zero-work statistic shape, and rejected production diagnostic range
guards without simulating successful compiler output.

Actual whole-stage run pending, to be executed once with the same shared
final CX/CXC artifacts. S20 interprocedural and later analyzer/index
scope remain frozen.

Reproduce:
    python3 tests/s19_native_typed_facts_unit.py
    python3 tests/s19_native_typed_facts_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/lex.phases
- https://eel.is/c%2B%2Bdraft/basic.lookup
- https://eel.is/c%2B%2Bdraft/module.import
