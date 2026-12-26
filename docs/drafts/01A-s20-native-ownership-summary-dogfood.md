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

Actual shared final compiler/CX run pending.

Reproduce:
    python3 tests/s20_native_summary_unit.py
    python3 tests/s20_native_summary_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/basic.life
- https://eel.is/c%2B%2Bdraft/dcl.init.ref
- https://eel.is/c%2B%2Bdraft/expr.call

S21 and later are not included.
