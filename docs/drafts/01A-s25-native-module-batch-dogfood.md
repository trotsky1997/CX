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

Actual final shared CX run pending.

Reproduce:
    python3 tests/s25_native_module_batch_unit.py
    python3 tests/s25_native_module_batch_cli.py --cx ACTUAL_CX --cxc ACTUAL_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
    python3 tests/s15_native_sdk_discovery_unit.py

Primary ABI object format reference: https://gabi.xinuos.com/elf/
