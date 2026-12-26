# S18 real Native BMI importer and explicit ordinary module dogfood (draft)

The independent workspace contains a real primary module provider package
and one application package depending on that provider through the
workspace. Source provider exports a scalar C-linkage function
public_choose(int) noexcept and keeps a distinct static private helper.
The application imports the named module twice and calls the exported API
with 7 and 8, checking real results 42 and 17. It has no declaration of
the exported prototype other than the import itself and no BMI-generated
source, source concatenation, GCC/Clang PCM/GCM, or host compiler fallback.

Canonical CX explicit `build/run --mode ordinary-module --offline`
uses the installed Native SDK and actual fresh provider object plus real
Native S17 BMI. Provider compilation remains independently Strict.
The ordinary importer consumes only the exact BMI mapping and typed
export metadata, not a representation of the imported function body
safety. Its actual proof must say ordinary-native and bodySafety unproved.
The default Strict route attempts actual Native compilation and rejects
the imported body; it must never fall back to ordinary automatically.
No general cross-unit safety proof is claimed (S20 frozen).

Trace the actual provider then importer, validating selected SDK, distinct
object/BMI/facts paths and exact explicit module mapping; the importer
does not read provider source as an extra compilation input. Compare
actual importer fact fields with the independent bounded S17 BMI binary
reader and actual public readback: repeated import reuse, one actual
exported scalar binding, two selected calls, no private function binding.
Validate the actual provider object symbol against the consumer's
undefined C symbol and two direct-call ELF relocations. The real Native
internal linker consumes exactly those two fresh objects and the
installed SDK runtime archive closure; its accepted image facts and
real program execution return 42. Counts and elapsed time are actual
observations of the end-to-end actions; no isolated baseline.

Controlled refusal tests replace the same consumer source with a private
unexported-name lookup, invalid exported-call argument list or unmapped
module import. Also exercise the default Strict route with the legitimate
consumer source and the actual unproved-body diagnostic. Each failed
workspace action must remove newly attempted provider/importer outputs
and facts, preserve previous valid bytes, and execute neither linker nor
stale app. Restore the original source and actually rebuild and run after
each failure. Separately exercise real direct CXC Native importer
missing-BMI and wrong-name mapping to a genuine provider BMI, expecting
nonzero, no new object/facts/accepted sidecar, and no execution; restore
the genuine workspace and actually run it again. No invalid BMI is run.

Pure units check exact mapping/source/compiler/mode trace behavior and
refusal boundaries without treating synthetic input as an accepted
compiler result. Actual whole-stage run pending.

Reproduce:
    python3 tests/s18_native_importer_unit.py
    python3 tests/s18_native_importer_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary references:
- https://eel.is/c%2B%2Bdraft/module.import
- https://eel.is/c%2B%2Bdraft/module.interface

Current scope is one explicit local provider and consumer, not generalized
module DAG/scheduling/partitions/header units (later stages).
