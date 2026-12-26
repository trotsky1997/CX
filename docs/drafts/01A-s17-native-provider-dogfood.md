# S17 Native primary module provider-only dogfood (draft)

The real independent CX package is exactly one primary module interface
provider: sdk_provider, with a PUBLIC provider.cppm, static native kind,
modules enabled, declared export module and no importer or application
source in its manifest. It uses canonical CX build --offline --json and
the installed Native SDK selected actual driver's current module-provider
capability. The current prior Native Runtime Strict evidence and the
installed SDK contract remain mandatory, and no standard/host compiler
PCM/GCM, source concatenation, external linker, or fallback is used.

The real source declares a static private scalar helper with explicit
noexcept and an exported C-linkage scalar function public_choose(int)
noexcept, whose actual body calls that private helper. The canonical
provider compile is observed with exact module-provider=sdk_provider,
named BMI and facts outputs, prior Strict evidence, C++26, installed SDK
sysroot and actual provider.cppm path. This action produces a genuine
Native ELF object and Native BMI with their original accepted provider
facts and prior accepted safety sidecar. The provider-only CX report must
identify those exact output paths and no archive, link, importer or app
execution. Object and BMI are kept only in the freshly successful
provider directory.

Actual current provider proof and public CXC module inspect --bmi PATH
--json readback must agree with the independent bounded read-only
CXCBMI17 v1 binary metadata observer: exact module/target/edition,
actual BMI byte count, two typed declarations (one export, one private),
one read/written export record with exact public_choose name and symbol,
i32 result, i32 parameter, C linkage, actual global-module attachment
(the named module is the export purview, not a claimed named-module
attachment of the C-linkage declaration), resolved noexcept and real source
location. The actual emitted ELF object has the defined global public C
symbol; any retained private helper function symbol must be local. No
private helper is exported in the BMI. The inspector is read-only
metadata observation, not a semantic importer, source generator or fake
BMI. Pure malformed header/data guards never treat a synthetic file as
an accepted BMI or execute it.

## Separate ordinary C ABI provider-object runtime witness, no importer

The fixture includes one separate ordinary non-importing C++ witness,
not in the provider manifest. It declares the already exported genuine
C ABI symbol public_choose, calls it with actual inputs 7 and 8 and checks
the distinct results 42 and 17. It is compiled exactly once by the same
actual installed Native CXC, and the real accepted provider object from
each successful provider build is linked together with that object by
actual cxclinker. The read-only ELF witness matches the real undefined
consumer symbol with the actual defined provider symbol and two emitted
direct-call relocations. The actual link consumes the installed SDK
closure and accepted native link/image proof, then the ordinary program
returns 42. No BMI is imported or passed to its compiler/linker, and no
external-call Strict proof is manufactured. This is genuine object ABI
consumption using the existing admitted mechanism, not S18 module
importer semantics.

## Controlled provider-only refusal and transaction

Three changed actual module sources at the same source path cover:
- invalid export of a static/internal helper;
- declared primary module name different from selected sdk_provider;
- an import dependency outside this provider-only scope (S18 frozen).

Each actual compiler refusal must contain its precise source-bound
diagnostic and leave no newly published object, BMI, facts or fresh
provider directory. Prior valid provider outputs are retained unchanged
physically; no prior object, BMI or stale executable is linked or executed
after any failed action. The original valid source is restored after each
failure; actual provider compilation and BMI readback produce a distinct
fresh accepted artifact directory, and the separate legitimate ordinary
object witness relinks with that exact new object and executes to 42.

Actual Native provider compile and BMI inspect counts, real producer
typed/export/private/byte/read/write facts, and separate ordinary witness
compile/internal-link/app counts come from actual process traces and
read-back artifacts. Monotonic workflow/action time covers valid
providers, real failures, restoration, inspection and actual execution;
not an isolated baseline or unsupported speedup claim.

Reproduce:
    python3 tests/s17_native_provider_unit.py
    python3 tests/s17_native_provider_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

## Actual isolated run

The final same-artifact real CX/CXC runner completed with exit 0. The
initial independent read-only decoder failed on the real BMI until the
test was corrected to read the explicit little-endian target word
(linux-x64 SysV = 1) immediately after version; the producer was unchanged.
The four pure harness units then passed.

The real first provider object was 2,840 bytes and the Native BMI was
212 bytes. Its actual binary target, edition 26 and public inspection
matched two typed declarations, one private, one exported, and one
export record read and written. The record for public_choose is C-linkage
with global-module attachment, i32 result and i32 parameter, noexcept,
at provider.cppm:7:23. Actual defined ELF global public symbol and local
retained private helper status were observed; the ordinary generated
witness had the two actual direct-call relocations to the public symbol.

The three actual refusals at the same provider source path were:
- provider.cppm:3:19: Native module export cannot have internal linkage
- provider.cppm:2:1: native module provider name or primary interface does not match
- provider.cppm:3:1: native module provider does not support imports (S18)

Each refusal published no new object, BMI, facts or provider directory,
left the preceding valid pair byte-for-byte unchanged, and did not link
or execute a stale artifact. Every restoration compiled a new distinct
provider object and BMI, matched actual binary readback, and the separate
ordinary C ABI witness ran to exit 42 after checking both 42 and 17.
The provider-only route performed seven Native compiles (four accepted,
three refused), four BMI inspections and no links or app executions.
The distinct ordinary witness performed one Native compile, four
internal links, and four app executions (all exit 42). The observed
workflow took 2.733919201 seconds internally, 2.809950600 seconds outer
wall time including the trace harness; this is not an isolated
compilation benchmark.

No importer, module DAG, dependency graph or later standard-library
module scope is claimed (S18+ frozen).
Current prior Strict remains partial, not general module/cross-TU safety.

Primary language references:
- https://eel.is/c%2B%2Bdraft/module.interface
- https://eel.is/c%2B%2Bdraft/basic.link
- https://eel.is/c%2B%2Bdraft/basic.exec
