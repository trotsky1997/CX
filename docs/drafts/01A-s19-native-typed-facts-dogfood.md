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

## Actual final isolated run

The final actual independent CX/CXC workflow completed with exit 0
using the same installed Native SDK and shared final artifacts.
The initial actual report revealed a genuine nullable system-origin
field in a late Strict diagnostic; the CX consumer was corrected to
preserve the producer null rather than inventing source classification.
The final validator retained all actual source points and original
structured diagnostics, and no fixture change was required.

The scalar report had distinct selected overload entity IDs 30 and 32
with distinct function types 9 and 10. The actual local owner and
reference alias entities 35 and 36 had type IDs 13 and 14. The report
observed four genuine source/header dependencies (local and installed
SDK). Actual traversal work was 119 nodes; type requests 139 with 14
unique rows; entity requests 47 with 38 unique rows; 36 declarations,
21 expressions and 19 conversions. The real unrequested Native
producer statistic was zero requested, zero walk, zero type/entity
requests and rows. The ordinary unrequested CX build requested neither
report.

The genuine frontend undeclared-name failure was at main.cpp:4:12
with the actual inclusive written-token end at column 23, one location
query and one range query; its code was null. The genuine Strict
CXN1003 uninitialized scalar read was at main.cpp:5:12, with system
origin and token range null, zero location/range queries. Both failures
published no accepted object or safety sidecar, did not link or execute
a stale app, preserved the prior valid app bytes, and each restored
actual CX run returned 42.

The real ordinary module importer report contained the selected BMI
dependency and imported entity 3 with two actual selected calls,
13 conversions, three declarations, 15 expressions, 51 type requests
and four unique type rows, ten entity requests and four unique entity
rows, and 26 walk nodes. The separate actual Native module program
ran to exit 42; imported body safety remains unproved, not Strict.

Observed workflow work: eleven genuine compiler invocations, four
typed-facts requests, four diagnostic-facts requests, six internal
Native linker invocations, and three target executions returning 42.
The runner measured 5.726217291 seconds internally and 5.808501521
seconds outer traced wall time. The work counts are actual; the
elapsed time is not an isolated compiler baseline or speedup claim.

S20 interprocedural and later analyzer/index scope remain frozen.

Reproduce:
    python3 tests/s19_native_typed_facts_unit.py
    python3 tests/s19_native_typed_facts_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/lex.phases
- https://eel.is/c%2B%2Bdraft/basic.lookup
- https://eel.is/c%2B%2Bdraft/module.import
