# S20 grouped Native ownership summary independent user dogfood (draft)

This actual local Native C++26 project contains exactly two source files,
provider first, consumer second. It uses the installed current SDK via
the genuine explicit canonical `cx build/run --mode strict-program --offline`.
The genuine compiler invocation consumes both actual ordered source
files together in one Strict source group, producing one verified
combined Native ELF object and the matching ownership and original
Native safety proof. The actual internal Native linker receives exactly
this newly produced object; no ordinary fallback, imported external
sidecar, separately accepted unbound binary, or host compiler is used.

Provider defines the C ABI read-only function choose_count(const int&)
noexcept and returns the actual referred-to scalar. Consumer defines
relay_count(const int&) noexcept which forwards the checked immutable
borrow to the earlier provider twice. Main has two distinct initialized
const owners 42 and 17 and calls its local relay twice; the real program
checks both values and exits 42. The graph covers actual same-source and
cross-source selected calls, checked readonly borrow parameter binding,
immutable argument provenance, forwarding and read. No general mutable
reference, dangling reference return or arbitrary cross-TU/BMI body
safety is claimed. S17/S18 ordinary module route remains separate; this
scope is real closed-source grouped input, not a persisted proof cache.

Observe the actual Native producer's ownership fact schema, ordered
source paths, object identity and byte count, real work counters
(translation units, functions, edges, cross-unit edges, summary builds,
summary reuse, borrow parameters/arguments/forwarding/reads). A bounded
read-only independent ELF observer matches the actual defined global C
provider symbol, actual local relay and main definitions and real
direct-call relocations within the combined checked object. The real
prior safety and internal link/image proofs are still required; scope
explicitly partial Strict and current ABI.

Six same-path controlled source changes test an unsafe uninitialized
provider body, incompatible provider signature, missing concrete
provider definition, reference escaping its local owner, mutable-owner
argument and temporary argument. Actual compiler refusal must have the
corresponding source-bound safety diagnostic; no accepted new combined
object/ownership report/sidecar or fresh transaction directory survives.
Previous valid object, ownership/safety evidence and executable bytes
are unchanged. A rejected action must not link or execute a stale
image. After each change restore the exact original source and perform
a new actual grouped Native computation, link and execution to 42 with
a distinct fresh transaction. No use of previous successful summary
can hide a changed callee. The work counts represent observed compiler
and actual invocation work; same-path refusal and recovery are required
functional tests, not an isolated benchmark.

Pure unit checks exercise exact ordered source/flag/target shape and
refusal code/source binding without manufacturing accepted proof.

## Actual final isolated run

The final exact independent user workflow passed on the first actual
shared final CX/CXC artifact run, exit 0. The accepted ownership facts
reported proved-closed-source body safety, two translation units,
three checked function summaries built, four selected call edges
(including two cross-unit edges), four summary reuses, two readonly
borrow parameter checks, four borrow argument checks, two forwarding
checks and one borrow read check. The emitted function signature and
unit identities matched the actual provider, relay and main graph.
The genuine combined 3,528-byte Native ELF contained global
choose_count at offset 0 (size 4), relay _Z11relay_countRKi at offset
16 (size 53), and main at offset 80 (size 86). The two actual
cross-source E8 call relocations were at offsets 27 and 41, type 4,
addend -4, and the two same-source E8 relocations were at offsets
107 and 123. Internal linking produced a 4,096-byte ET_EXEC image
with entry address 4194720; the actual program verified 42 and 17
and returned 42. This is a same-invocation source proof, not
general persisted or cross-process ownership proof.

All six controlled failures were actual source changes:
- unsafe-provider: provider.cpp:4:12 CXN1003 uninitialized scalar;
- wrong-signature: main.cpp:4:17 and 5:20 CXN0001, no verified summary;
- unknown-provider: main.cpp:4:17 and 5:20 CXN0001, no verified summary;
- escape: main.cpp:4:12 CX2004 local reference escape;
- mutable-owner: main.cpp:5:25 CXN0001, immutable owner not proved;
- temporary: main.cpp:4:25 CXN0001, immutable owner not proved.

Each failed action left no new accepted combined object, ownership
report, safety sidecar or fresh transaction directory, preserved the
preceding real products byte-for-byte, and did not link or execute an
earlier image. Each restored source group was freshly compiled, then
internally linked and actually executed to 42. Actual observed work
was fourteen grouped compiler invocations with 28 source inputs,
eight internal linker invocations and seven target executions.
The observed complete workflow took 5.363860901 seconds internally
and 5.451078999 seconds outer traced wall time. These are actual
functional workflow counts and timings, not an isolated compile
baseline or speedup claim.

Reproduce:
    python3 tests/s20_native_summary_unit.py
    python3 tests/s20_native_summary_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/basic.life
- https://eel.is/c%2B%2Bdraft/dcl.init.ref
- https://eel.is/c%2B%2Bdraft/expr.call

S21 and later are not included.
