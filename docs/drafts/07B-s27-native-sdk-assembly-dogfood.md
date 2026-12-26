# S27 independent actual component-selective Native SDK assembly (draft)

The actual S27 installer creates two fresh isolated installed roots
from the same actual Native driver: native-minimal (core) and
native-modular (core + optional modules). Each contains the actual
bounded eight standard headers and two-member Native runtime archive.
The modular installation additionally compiles the authored cx.sdk
C++23 provider through the real Native Strict provider route into its
actual installed BMI and distinct object. Observe the installer process
and exact staging lineage, actual runtime object compiles, optional
provider compile, physical bytes and export counts; no external
compiler/archiver or downloaded/untrusted code. The modular source
interface is independently decoded as real typed BMI with the two
public i32(i32,i32), C-linkage global-module noexcept exports min/max;
both actual ELF definitions must be distinct.

Direct CXC inspect and canonical CX toolchain show on both roots
request the exact selected closure. The default core query on a
modular installation cannot open either optional BMI/object nor claim
nonzero optional work. Explicit modules selection borrows actual
installed files, checks their physical identity, typed records and
reported bytes. The current component matrix only supports local
Linux x86-64 and this bounded closure, not full-platform/full standard
library claims. The actual standalone core app builds and runs via
default Strict against each selected root; inspect physical cstdint/
climits headers and real installed archive and the actual accepted
source Strict report before accepting genuine output42.

Separate ordinary Native standalone runtime source uses installed
C/C++ wrapper headers and actual selected memory/string runtime
members (two). Overlapping movement in two directions and string
comparison verify the real library behavior, actual internal link
and executable result42. The C++23 CX module application manifest
explicitly selects sdk-component modules and mode ordinary-module.
It imports cx.sdk directly from the installed BMI, links the actual
installed provider object plus ordinary importer object, and checks
four distinct min/max calls before exit42. Verify exact physical
two direct-call relocations per selected exported symbol; preserve
raw importer receipt, no imported-body Strict claim and no
manufactured provider recompilation/foreign module format.

Controlled negatives include modules selected from core-only root,
unknown component, wrong target, default Strict SDK module route,
and a temporarily absent optional BMI. Direct and CX reports reject
the invalid selected closure without compiler/link/stale target.
While the optional BMI is absent, default core query and core app
still succeed without opening optional material. Restore the exact
BMI bytes and run actual optional module app again to 42. Also a real
unsupported installer component must not publish an installation.
Verify the other independent core root's contents/driver identity
were untouched and it still builds/runs. No content digest
computation or manual verification added by the observer.

Pure optional-open/process lineage guards and current SDK capability
unit attest only their inert shape checks, not actual execution.
Retain actual install/discovery reports, observed work counts and
monotonic times for all real actions; no baseline comparison.
No CPS or S28 scope.

Actual final shared CX run pending.

Reproduce:
    python3 tests/s27_native_sdk_assembly_unit.py
    python3 tests/s27_native_sdk_assembly_cli.py --cx ACTUAL_CX --cxc ACTUAL_RAW_CXC --installer ACTUAL_INSTALLER --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
    python3 tests/s15_native_sdk_discovery_unit.py
