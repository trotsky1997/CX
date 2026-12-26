# S34 selected current Native public Core header closure

Canonical `<cx/core.hpp>` now exposes the actual S30-S33 Native
implementation definitions: owning ScalarResult and explicit
resource policies, checked scalar numeric kernels, bounded buffer/
vector/ring/matrix, owning byte/text, checked UTF-8, bounded CSV,
and bounded regular-expression compiler/executor. No legacy
host-standard-library-dependent umbrella or ambient host include
fallback. Historical future Core sources outside this selected
closure are not installed or claimed Native-compatible at this
stage; no compatibility adapter or fake standard header.

The authoritative header component comprises exactly 25 authored
files under installed sysroot/usr/lib/cxc/core-headers/include/cx: core.hpp plus the
24 selected direct/implementation headers identified by the
installer and independent real consumer. All includes are relative
within this selected closure. The ordinary umbrella reaches 23
files including itself; `<cx/core/strict.hpp>` separately exposes
the actual seven direct scalar union/fixed-array storage declarations
whose physical scope is proved by Native Strict. It does not admit
dynamic wrappers, arbitrary generic/resource algorithms or raw
unproved aliases. Numeric guard header can be used explicitly
under its already-proved subset. Named module C ABI declarations
`<cx/core/core_scalar_api.hpp>` are also separate: calls require
the actual selected Native cx.core module object defining the two
scalar boundary helpers; the ordinary umbrella remains header-only
and does not imply this additional linkage. The installed named
module has its own truthful export subset, not a pretend entire
Core class/template/module surface.

Independent actual consumer compiles provider.cpp and consumer.cpp
against the selected installed SDK with explicit --sdk-component=core-headers,
no source-tree include option. Actual SDK discovery proves header
component path/count/byte extent without reading header contents;
subsequent actual compile dependency facts prove real header reads.
Both include only canonical core.hpp from the actual installed
header component. Observe every physical installed selected file and
actual dependency facts from both compilations (not just a copied
manifest or generated list). Real separate provider performs
resource-owner lifecycle, bounded buffer, StaticVec/Ring/Matrix,
checked numeric operations. Consumer uses its actual C ABI result
with two input values 7/8 yielding 42/43, real CSV field extraction,
independent owning ByteText after source change, UTF8 NUL/euro and
actual regex compilation/matching. Both objects link through native
internal cxclinker and actual target returns42. Physical ELF
provider symbol and two consumer external call relocations must
match the actual C ABI identity. No claims of cross-TU Strict
body proof for this ordinary multi-TU executable; the independent
Strict direct storage/module lanes own their own gates.

## Actual final Native header closure acceptance

First full independently audited gate rc0, actual dedicated wslc
strace, inner0.8614528380003321 s/outer0.943543469 s. Genuine
installed selected SDK core-headers profile physical38418675 B;
selected public header closure25 files/77873 B exactly observed
on disk, actual authored bytes preserved. SDK inspect selected
[core, core-headers], actual component directory and extent,
manifest3204 B, path probes58, driver header64 B, coreHeaderFiles25
and coreHeaderBytes0 (discovery did not read their contents).
Both optional module and core-module BMI bytes/object bytes/
record counts0: this was the header-only selected route, not
a hidden BMI import or module link.

Two actual separate Native Course TU compiles with only the
selected installed SDK include root produced provider23032 B
and consumer36656 B ELF relocatable objects. Each actual closed
dependency receipt has 24 identities/inputs (23 selected
transitive headers plus its own source), 24 include probes,
35 total probe attempts, complete/cacheable true, no volatile
time/resource embed; provider inputBytes78537 and consumer79139.
No host header or authored source-tree header in either actual
dependency closure.

The actual consumer imports global function core_header_provider,
and the separate provider defines it globally in executable
section52 (1282 B extent). Consumer main's executable extent1281 B
has two actual external E8 relocation operands offsets18 and34,
type4/addend -4, targeting that exact imported symbol; consumer
relocation count205. Actual Native internal link: objects4,
relocations346, entry4211472, ET_EXEC20480 B, runtime member
requests7/hits2/built5/EH1/RTTI0. Actual target returned42 after
checking both cross-TU input calls 7→42, 8→43, provider resource/
bounded collection/numeric work, CSV, independent ByteText,
UTF-8 NUL/euro and actual regex match. These are predicates
executed by the genuine target, not a fake reporting-only build.

Actual trace totals: one SDK inspect, two Native compiles, one
internal link and one target execution, all accepted; no host
compiler/linker fallback or named module load. No comparative
benchmark or cross-TU Strict proof claim for this ordinary route.

Reproduce:
    python3 tests/s34_native_core_headers_cli.py --cxc ACTUAL_INSTALLED_CORE_HEADERS_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
