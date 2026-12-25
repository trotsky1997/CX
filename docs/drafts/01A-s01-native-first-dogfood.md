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
reported unit sources and objects and actual accepted CX sidecars published next to the traced object paths,
not the temporary per-invocation CXC report, not inferred compilation counts.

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
with an actual caller diagnostic propagated by CX; the rejected object and
published accepted sidecar must both be absent. CX intentionally removes
its temporary report directory after the compiler returns, so a rejected
persistent JSONL is not part of the product contract. No Native linking and no stale executable invocation is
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

Actual stage acceptance: the complete independent dogfood runner passed (exit 0).
The same final stage CX/CXC artifacts were used throughout; see the actual
results below. The rejected sources were never executed.

Primary language reference for uninitialized automatic object reads and the
C++26 distinction between indeterminate/erroneous values:
https://timsong-cpp.github.io/cppwp/basic.indet

The first genuine default multi-TU build reached the acceptance runner but the
runner tried to reopen the transient CXC report after the compile process
ended. The actual product publishes accepted safety evidence at the stable
<object>.native-safety.jsonl path and removes the rejected object's sidecar.
The runner now binds the observed compilation's -o path to that stable
published file, verifies its exact accepted policy/summary against the CX
build report, and binds rejected diagnostics directly to the real output and
source line of the observed Strict invocation. No product code or proof
policy is altered.

Final actual acceptance after correcting the sidecar reader: the independent
runner exited zero using the already-built final stage CX and actual Native
CXC, with no rebuild of the toolchain. Default CX build/run produced two
Native objects, actually linked them independently, and ran the valid app
with exit 42. The real published mode-1 scalar Native reports had errors=0,
unsafe=0, initializedFunctions=1 for a.cpp and initializedFunctions=2 for
main.cpp. This is an actual multi-source link, not an external-call claim.

Replacing the same a.cpp with the uninitialized scalar read produced the
actual CXN1003 caller diagnostic at line 5 column 12. Replacing it with
the unsupported aggregate produced CXN0001 at line 3 column 1. Both actual
Strict invocations were observed; both rejected object files and accepted
sidecars were absent, no linking happened and no stale executable was
invoked. The same project was restored after each failure and actually
recompiled, relinked and exited 42 both times. The isolated runner units are
6/6 after the correction. This completes the scoped Native-first dogfood
acceptance only, not a full-language Strict guarantee.
