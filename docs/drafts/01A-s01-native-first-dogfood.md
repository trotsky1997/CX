# S01-r2: default Native-first, fail-closed CX dogfood (draft)

The fixture is a genuine source-only CX package, with cpp=26, compiler=cxc,
native kind=app, modules=false, and two distinct .cpp sources. It uses no
standard library, no third-party SDK, no Hosted frontend and no hand-written
object artifacts. The actual Native scalar safety profile must be selected by
ordinary user commands:

    cx build --offline --json -j1
    cx run --offline

The user does not pass --native/--native-strict, --strict, or any compiler
override. The actual CX/CXC executables are supplied externally by the real
stage build. CX_CXC points at that actual stage Native CXC executable, not a
mock. The package's main calls its same-TU scalar function and exits 42;
a.cpp contains a second legitimate scalar definition and the actual
independent linker must receive both Native-emitted ELF object files. This
establishes a real multi-source build/link/execute contract, not an
external-TU function-call proof: arbitrary external call bodies remain
outside the currently scoped Native scalar proof. The runner requires both
reported unit sources and objects and actual matching CXC sidecars from the
process trace, not inferred compilation counts.

The independent process receipt uses strace -f -e trace=execve and sees the
actual successful execve operations from CX through CXC, internal cxclinker,
and the executed user ELF. Every -c must be the actual CXC path, Native
backend, Strict admission, no standard include fallback, and a distinct
real --safety-report file. The declared scope must be native-scalar-scope-v1,
fullStrict false, policy mode 1, Native backend, accepted zero unsafe/error
summary and at least one actual checked function. The initial build must emit
two ELF objects and link both actual object paths; the actual run must
recompile with the scoped gate, relink and execute one actual app, whose exit
status is 42. A full Strict guarantee is not claimed.

Without altering package/output identity, the runner replaces a.cpp at its
actual source location with two distinct failing inputs:
- an uninitialized scalar read, requiring a real caller diagnostic CXN1003
  at the expected source line;
- an aggregate outside the current scalar support, requiring a real caller
  diagnostic CXN0001; unsupported is a failure, never a successful proof.

Each cx run --offline must fail only after actual Native checked compilation
with its real sidecar; no Native linking and no stale executable invocation is
allowed, including a changed path with the configured app name. The rejected
object path must no longer exist. A prior successfully linked application is
permitted to remain on disk, but is not allowed to execute. The runner then
restores the source and requires an actual checked two-object rebuild/relink
and program exit 42, so ordinary errors cannot silently corrupt a later run.
The negative source is never executed. No hash/baseline or simulated compiler
is used. The separate runner-unit tests cover trace parsing, report policy,
both object inputs, and stale invocation detection using synthetic rows only;
they cannot satisfy actual build/execute acceptance.

Reproduce from the actual current phase tree:

    python3 tests/s01_native_first_dogfood_unit.py
    python3 tests/s01_native_first_dogfood_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_TEST_DIRECTORY --receipts ACTUAL_RECEIPTS_DIRECTORY

The actual stage build, execution receipt and negative diagnostic are pending;
no roadmap leaf is checked until the full actual fixture passes.

Primary language reference for uninitialized automatic object reads and the
C++26 distinction between indeterminate/erroneous values:
https://timsong-cpp.github.io/cppwp/basic.indet
