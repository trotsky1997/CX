# S25 real local Native module batch user dogfood (draft)

Two independently authored named module interfaces export distinct C
scalar APIs. Both include private static helpers not present in public
BMI records. The app imports sample_alpha and sample_beta and repeats
the first import. Actual selected calls alpha_choose(7/8) return 19/17,
beta_choose(7/8) return 17/19, and the application exits 42 only after
checking all four results. An unrelated workspace module fails if
compiled; it must never enter the selected closure.

The source-only ordinary-module app builds from the actual selected
workspace dependency graph through one explicit Native CXC batch call.
The actual ordered TSV is retained. It declares two separate provider
source/object/BMI/proof/safety rows followed by one ordinary importer
row with exact mapped module names. No source concatenation, foreign
PCM/GCM or per-TU compiler processes. Each provider retains an actual
accepted source Strict report; importer body safety remains unproved,
and the explicit ordinary route never implies transferable Strict
proof. Default Strict is rejected before any compiler batch.

Read the real emitted BMI bytes separately, compare all typed export
records with raw reported provider facts and actual ELF symbol identity.
No private function appears in the typed interface; any retained
private ELF definitions stay local. Compare actual distinct importer
objects and four physical direct-call relocations to the two exported
symbols (two each), actual exact link inputs and read-only linked
executable proof. The importer borrows the previously validated
provider readback in the actual batch, rather than rereading the
physical BMI. Observe the actual aggregate count of two provider BMI
writes/readbacks, zero importer physical BMI reads, two bound records,
three import requests, one repeated source module reuse and two
provider readback reuses, and distinct object outputs. Count actual
batch invocation separately from the three compiled units.

Controlled same-path negatives exercise default Strict, private-name
lookup, wrong provider identity, unknown imported module, changed
provider compile error and a real dependency cycle. Every failure must
leave previous accepted generation bytes unchanged and no fresh
generation, link or old executable invocation. Restore the submitted
source/manifest, recompile in a fresh genuine batch, re-link and
re-execute to 42. Record actual diagnostic locations/reasons rather
than asserting a fake successful reader. The ordinary module provider
scope is independent only, no transitive module definition merge,
per-TU incremental reuse or caches added by this fixture.

Pure TSV/trace observer units use inert shaped input only; they never
pretend to be actual producer output. SDK profile expectations migrate
the same actual required moduleBatchScope, rejecting older profiles.
Real final workflow retains actual process traces, proof/typed counts
and monotonic action times, not a baseline or benchmark.

Actual final independent shared-artifact fixture passed first run,
exit 0. The initial build and run each invoked one actual batch with
three compiled units and distinct artifacts: sample_alpha object
2872 bytes/BMI 228 bytes; sample_beta object 2864 bytes/BMI 224 bytes;
importer object 1176 bytes. Each provider's public BMI contained one
export (C-linkage global-module i32(i32), noexcept) and separately
counted one private function, two typed declarations total. Actual
provider source Strict had two initialized functions, zero errors
and zero unsafe. The importer remained ordinary with unproved body
safety, not an accepted Strict source report.

Actual batch manifest 2326 bytes, 15 path checks; two BMI writes/two
records/452 bytes and two physical producer readbacks/two records/452
bytes; importer zero physical BMI reads/records/bytes, two logical
bound records/452 bytes, two validated readback reuses. It made three
import requests, loaded two distinct modules, reused one repeated
source import, selected two typed bindings and four imported calls.
Actual four typed signature checks, two visible binding checks and
two lowered import symbols. Aggregate object bytes 6912. Native
batch internal elapsed was 215886999 ns (initial build) and 215711824 ns
(initial run), not a benchmark comparison.

Actual ELF caller direct E8 relocations for alpha_choose were at
offsets 7,32; beta_choose at 57,82, all type4/addend -4. The real
Native link used three separate compiled objects plus runtime core
(four linked objects), 16 relocations, 375 text bytes, SDK archive two
decoded and zero selected members. Independently observed x86-64
ET_EXEC 4096 bytes, entry 4194752. Actual target returned 42 after
checking all four outputs.

The final actual six refusals were: default Strict module error
requiring explicit ordinary-module --offline with 2-31 independent
local providers (no batch); private-name app/main.cpp:6:9,
undeclared function name; wrong identity alpha/provider.cppm:1:1,
native module provider name or primary interface does not match;
app/main.cpp:2:1, no explicit native module BMI mapping for
unknown_beta; provider compile alpha/provider.cppm:7:12,
undeclared function name; and package dependency cycle
alpha -> beta -> alpha (no batch). Four changed source cases
actually invoked and rejected the batch. Every refusal retained
previous generation bytes, published no fresh generation, invoked
no linker or stale target and restored genuine run42.

Actual workflow: 12 batch invocations, eight successful native
links, seven target executions, 24 compiler driver queries, no
external compiler fallback or Internet connection attempt. Whole
runner elapsed 7.259241273975931 seconds internally,
7.313567836 seconds externally. Pure batch observer units 2/2;
updated SDK discovery units 3/3. No S26 incremental/cache claim.

Reproduce:
    python3 tests/s25_native_module_batch_unit.py
    python3 tests/s25_native_module_batch_cli.py --cx ACTUAL_CX --cxc ACTUAL_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
    python3 tests/s15_native_sdk_discovery_unit.py

Primary ABI object format reference: https://gabi.xinuos.com/elf/
