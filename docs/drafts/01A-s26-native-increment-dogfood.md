# S26 independent actual Native translation-unit increment (draft)

A task-owned local two-package app/static DAG carries three actual C++26
translation units. App main and aux include the same local shared header;
the support package's separate TU includes its own header. Main's
conditional scalar result witnesses the active source/header values
rather than trusting compiled/hit statistics. The current explicit
ordinary-native route has no cross-package Strict claim. Cold compile
must invoke three real Native compiles and the internal linker. The
unchanged run must execute the accepted current app with zero compiles
and zero links. Mutate the main source's comparison literal 42 to 41
without changing byte length or its nanosecond mtime, verify actual
changed bytes and equal stat values, and require only main compile,
necessary relink and actual result 17. Then change the shared local
header macro 42 to 41, also same size/mtime, which must compile the
two observed dependent TUs only, link and restore application result
42. Changes to an unused header and unrelated text must trigger
neither compile nor link. Actual CXC dependency receipts must name
the source and selected physical header, including the real opened
probe and input identities. Read the actual per-unit dependency
receipt, compare size/device/inode and actual paths; do not recompute
manual source hashes or trust mere timestamps. An invalid main source
must fail compile without link/stale run, preserve the prior current
products, and exact restored bytes permit current receipt reuse.

A separate selected single-TU default Strict member deliberately
remains fresh even when its input is unchanged. Each successful
execution reads the real source Strict sidecar; an uninitialized
value change must be rejected at compiler safety gate, no linker or
stale target, and restore succeeds. No ordinary cache receipt authorizes
a current Strict proof.

The module portion copies the genuine task-owned S25 two-provider
workspace. Cold ordinary-module uses one actual three-unit batch;
unchanged must use zero batches/compiles/links. The same-size/mtime
change to alpha's private implementation returns 18 instead of 19,
which must compile only that provider, retain the other provider and
importer object, and link a changed actual app producing exit 1
(intentional witness). Verify actual provider public-interface
projection and physical BMI equality. Next restore the private
return value while removing the public exported noexcept qualifier:
same import source and different actual typed interface require a fresh
alpha provider and actual importer, leave beta reused, link and
run42. Restoring the original public signature again requires provider
and importer; link reuse is correct only if the actual linkable
object bytes are identical. A later unsafe changed provider must
be freshly checked and rejected, never use an old Strict sidecar to
authorize changed source; restore the old genuinely accepted inputs.
Provider safety reports are prior ordinary-module input evidence
when a product is reused, not a current general Strict hit.
The independent physical reader verifies distinct actual BMI bytes,
typed signatures and two calls to each provider in the real importer
object; link proof must agree with the executable bytes. No fake
batch receipt is expected on selective/reused builds.

Audit actual CXC process execs and Native linker/target invocations
via strace, no foreign compiler, no network or unselected package
work. Verify preserved earlier object/image bytes for rejected or
reused actions, no new/stale executable invocation, and exact
compiler/batch/link counts against actual incremental receipts.
Record workflow/per-action monotonic elapsed, not a baseline.

Pure same-size/time mutation and process guard units use inert trace
lines only; they are not actual product evidence. Migrate genuine
SDK capability tuDependencyScope to the current version without an
old compatibility alias.

Actual final shared CX run pending.

Reproduce:
    python3 tests/s26_native_increment_unit.py
    python3 tests/s26_native_increment_cli.py --cx ACTUAL_CX --cxc ACTUAL_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
    python3 tests/s15_native_sdk_discovery_unit.py
