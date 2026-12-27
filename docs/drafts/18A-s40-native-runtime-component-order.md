# S40 G1 CP110: canonical runtime component order

CP109 original Strict CX entry refused the actual const owning
`vector<string>` comparison at `native_sdk_discovery.hpp:144`. The
canonical 16-component static const owner already exists in
`native_runtime_obligation.hpp`. Extract the declaration unchanged in meaning
into the private actual `native_runtime_components.hpp` dependency, using the
same `std::vector<std::string>` type as `Strings`. The prior reference-returning
function, owner lifetime, names and order remain unchanged. The single
discovery condition calls the exact domain-specific predicate; caller
(short-circuit runtime check) and every other profile/JSON/component check
remain unchanged. Other command callers and JSON-to-vector comparisons are
not changed by this scope.

The predicate compares size first, then the actual selected counted
string equality of each corresponding entry. It constructs no owner or
candidate and does not modify either input. This is not a generic vector
comparison, lexical ordering, or SDK addition, and imposes no new Strict
or static-object lifetime admission.

## Required actual controls (not measured until execution)

The genuine unit includes the new production header directly. It checks
all 16 canonical names in order, the same static owner/address, independent
reserved owners and counted bytes. It checks empty, short, long, swapped and
duplicate entries and independently wrong text, counted NUL and high-byte
suffix at each of the 16 positions, restoring exact owner bytes between
queries. Its required 54 accept + 53 reject results and stable owner
identity are validated by the actual target42. The only expected
allocation payloads are the existing canonical initializer temporary
owners and copied owner strings (32 total), canonical vector640,
independent vector680, and 17 reserved string allocations65. Actual
mmap/munmap traces must pair complete extents and account for the entire
run, with no allocation by the predicate. This expected ledger is not
actual evidence until the target runs; any genuine static-construction,
physical or cleanup refusal stops the gate and remains visible.

The existing selected Native compiler and actual combined freestanding
SDK must compile, internally link and run the actual fixture, retaining
dependency/typed diagnostics, machine/ELF and link facts. An actual Strict
refusal must remain fail-closed. No original main causal compile before
direct pass and separate authorization; no old gate replay.

## Actual first direct gate (retained)

Verified immutable CP109 selected compiler, freestanding-runtime; raw
native-runtime-component-order-direct. Actual ordinary compile 3.364829710s
accepted ELF80984B; 47 input identities / 171597B / 460 probes, actual
120 functions / 3569 LowIR / 3231 MIR / 22229 code bytes. Actual internal
link 1.746125744s, 10 objects / 2000 relocations / 53368B executable.
Actual target42 .073025448s accepted all 107 semantic and owner checks.
The observer initially expected only 51 mapped SDK-owner extents and
stopped after target, before Strict. Actual trace retained 52 exact
address/extent-matched maps and releases, each total5486B, no failed map.

The additional extent is not an allocation by the component predicate:
actual local-static constructor object relocates its precise destructor
callback at a8a and calls atexit at a8f, then releases the guard at aa1
(native runtime guard wake immediately after the registration map).
The actual generated provider in dev/src/native/link/runtime_support.cpp
registers the callback via a 24B function/next/argument process node;
dev/src/native/link/runtime_library.cpp emit_process_list calls it
then releases that node. The separate Native internal mapped allocator
rounds the requested24 to32, adds its 16B header (48B total, not the SDK allocator's observed 39B overhead).
The actual ordered maps are 16 temporary strings, 640B canonical vector,
16 copied strings (SDK overhead39 each), the single 48B exit node,
then 680B independent vector and 17 separate 65B reserves (SDK overhead39).
All independent queries occur after the final reserve; no further
mapping; exact registration extent released last, after the static owner.
Actual target trace and ELF/machine proof retained unchanged. Corrected
observer must verify this precise attribution and resume only the
unattempted Strict action, no compile/link/target replay. No original
entry probe until that missing control passes and a separate grant.

## Actual missing-only continuation

Raw native-runtime-component-order-resume; no repeat compile/link/target.
Retained positives revalidated and exact ordered allocation ledger passed:
51 selected SDK owners plus one actual 48B native static destructor
registration, all 52 matched maps/releases =5486B. The one previously
unattempted Strict compile actually returned1 in 3.611976341s with
unsupported CXN0001 and no object. Outer continuation 3.861s. Cumulative
direct4/4 actual accepted. No Strict lifetime/ownership admission,
generic vector comparison, or full Native product claim.

## Actual original entry causal result

After cumulative direct4/4, the sole genuine original CX src/main.cpp
entry-only C++29 Strict compile using verified CP110 selected
installed-g1-cp110-program-return-handoff-runtime returned1 in
5.090416262s (outer5.353s). The prior discovery144 vector comparison
crossed; actual complete diagnostic1/omitted0 at
native_sdk_discovery.hpp157:20..20 ambiguous overloaded comparison
in c.at("path")==location.generic_string(). Raw
cx-entry-selected-g1-cp110-runtime-components, 1486B process trace;
one native compile, no external connect/unexpected process, no
object/safety/link/target/full product. This is only a causal source
frontier; no further source change or probe in CP110.
