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

Actual shared final Native header closure gate pending.

Reproduce:
    python3 tests/s34_native_core_headers_cli.py --cxc ACTUAL_INSTALLED_CORE_HEADERS_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
