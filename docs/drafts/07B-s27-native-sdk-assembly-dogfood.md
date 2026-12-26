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

Actual final independent gate passed exit 0 with the same final
production binaries after the exact argument-observer correction.
Core installation was 38,245,600 bytes and modular installation
38,248,515 bytes, each with eight headers (8952 bytes), two runtime
objects (2984 bytes), two-member archive (3374 bytes) and two actual
Native runtime compiles. Modular alone additionally compiled the
real Strict provider once (75,468,475 ns actual compile), yielding
364-byte BMI/2408-byte ELF object and two typed records. Core's
optional compile elapsed and optional bytes/records were zero.
Both installer invocations used zero external archives/compilers.

Core manifest 714 bytes, modular 857. Direct and CX core selection
on both roots actually performed 31 path probes, 64 driver header
bytes, archive 3374 bytes/two members and no optional module opens
or optional bytes/records. Explicit modules selection on modular
actually performed 37 path probes and opened both optional files,
reporting 364 BMI bytes/2408 object bytes/two records. Core selection
even with the optional BMI temporarily absent was unchanged: 31 probes,
zero optional opens/work. All four actual default core app runs
(minimal, modular, modular absent-optional, minimal reuse of root)
returned42 after fresh Strict compilation: four observed installed
header paths (cstdint/climits/stdint.h/limits.h), 30 installed SDK
file opens per source, two runtime archive opens per link, two
initialized functions/zero unsafe/errors, 2744-byte object and
4096-byte executable entry 4194656.

Separate actual ordinary runtime opened six required installed header
paths (cstring/string.h/cstddef/stddef.h/cstdint/stdint.h), 30 SDK
file opens and two archive opens. Actual internal link selected two
of two runtime members, reported four linked objects/17 relocations,
1783 text bytes, ET_EXEC8192 bytes/entry4196208, and actual run42
after observing both memmove directions and strcmp results.

The installed C++23 BMI's public typed records min/max originated
at lines 5:23 and 9:23, each i32(i32,i32), C-linkage global-module
and noexcept. Two physical global definitions at offsets 0 and 16,
each size16. Actual ordinary SDK importer object 1200 bytes,
one import request/one physical BMI read (364 bytes/two read and
bound records), two imported functions and typed bindings, four
calls, six signature checks/two visible bindings/two lowered symbols,
zero batch reuse. Exactly four physical E8 relocation fields
(type4/addend -4), min offsets 12/72, max 42/102. Actual internal
linked ET_EXEC4096 bytes/entry4194720; initial and restored app
executed42 without recompiling the installed provider and without
claiming importer-body Strict proof.

Observed direct and CX refusals of selecting modules from minimal
reported 'native SDK module components are not installed in the
selected profile'; direct unknown component reported unsupported
Native SDK component: unknown. Canonical CX unknown component
actually rejected before driver query with exit105, cx-error/1
status invalid/arguments, '--component: unknown not in {core,modules}'.
The first harness expected a later generic component diagnostic;
the corrected harness checked the exact early rejection, keeping
all no-work/no-stale checks. Direct windows-x64-gnu rejected unsupported
target; CX reported Native SDK assembly only supports local Linux x64.
Default SDK-module Strict rejected requiring explicit ordinary-module
--offline. Direct selected discovery, CX selected discovery and CX
module run all refused the absent BMI as missing, linked or not a
bounded complete regular file. Earlier app products remained intact,
no fresh generation/compile/link/stale target. Restoring the actual
BMI yielded the same genuine optional module app42; other core
root content and driver identity remained unchanged and it ran42.
Genuine unsupported installer component produced no installed root.

The actual audited independent workflow counted 12 Native compiler
invocations (five assembly and seven consumption), seven internal
links and seven target executions, 33 selected-driver queries,
zero external compiler/archive or Internet connection attempts.
Inner elapsed 6.323400737019256 seconds, outer gate 6.417520068
seconds. Pure observer units2/2 and SDK discovery units3/3.
No CPS or S28 work.

Reproduce:
    python3 tests/s27_native_sdk_assembly_unit.py
    python3 tests/s27_native_sdk_assembly_cli.py --cx ACTUAL_CX --cxc ACTUAL_RAW_CXC --installer ACTUAL_INSTALLER --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
    python3 tests/s15_native_sdk_discovery_unit.py
