# S15 Native SDK target and component discovery dogfood (draft)

This stage discovers a legitimate current Native SDK and validates its
effective target, layout and components. It does not install SDKs, acquire
headers or libraries, create an arbitrary target package, or claim hosted
compiler fallback. S16 owns SDK install and consumption. Existing
source-only Native Strict runtime scope and current native-link proof remain
required for the minimal actual user build/run witness.

The independent fixture uses an isolated root containing the actual current
CXC artifact and the documented minimal cxc.sdk.v1 descriptor, constructed only in the
test-owned prefix with the real current driver. A
successful discovery must identify the actual selected driver/root, target
information and real declared component/capability records, not an older
seed SDK or guessed system include/library paths. Actual process traces
must show only the selected Native CXC and no external compiler/assembler/
linker. Discovery is read-only after fixture staging: actual CXC
sdk inspect --root PREFIX --target linux-x64 --json and canonical CX
toolchain show --json --target linux-x64 must identify the same staged
actual driver and SDK, without compiling, linking or executing an app.
CX selects it via CX_CXC=PREFIX/bin/cxc, not a synthetic PATH wrapper.
The valid documented minimal layout is bin/cxc, sysroot/ and
share/cxc/sdk.json (native-minimal, version 0.1.0, Linux,
x86_64-pc-linux-gnu, driver file record kind native-driver). No hash is
calculated or checked by this fixture.

The actual cxc.native-sdk-discovery.v1 report requires
native-sdk-layout-v1, Native/CXCfronted, accepted true, exact Linux x64
target and triple, x86-64-sysv-itanium, ELF64, pointer/long bytes 8,
canonical root/manifest/driver/sysroot and same-file driver identity.
The genuine ELF executable header is observed; manifestBytes equals its
actual descriptor file length, and driverBytes is the actual bounded
64-byte ELF header read, never the full executable file size. The positive
pathProbes count is actual root-depth-dependent discovery work, not a fixed
number independent of prefix depth. Components are the
driver file; in-process frontend, linker and runtime at that same actual
driver; sysroot directory; headers/libraries deferred and unavailable with
null paths. Actual capabilities must include native compile, the current
Strict runtime/link proof scopes, Course initial-thread runtime and static
TLS capability. No deferred component is claimed available. CX exposes the
actual original discovery object as nativeSdk in toolchain show JSON and
compiler.nativeSdk in build JSON.

The minimal real two-source package uses the current source-only default
CX build/run and no standard-library headers, external libraries or SDK
install step. Both independently compiled TUs retain the prior Native
Strict runtime and ABI/machine/safety evidence. The actual selected SDK
driver performs both compiles and internal linkage, and main returns the
observed value 42 after a meaningful boolean/noexcept-controlled branch.
The second TU is compiled and linked but not assumed to extend the current
cross-TU Strict source proof.

Controlled negative discovery cases must demonstrate actual wrong target
(known canonical windows-x64-gnu, unsupported on this Linux x64 Native
executor), a missing driver-component descriptor record, a mismatched
AArch64 triple, and a sysroot component path with ../outside escaping the
explicit root. The latter points only to an existing directory owned by
this temporary fixture, so refusal is a path constraint, not a missing-file
accident. The direct CXC inspector rejects with the corresponding actual
component/target diagnostic, and real CX run on the same project rejects
the changed target or SDK before compiling. Every mutated component/root belongs only to the isolated fixture;
no machine/toolchain installation is modified, no outside sensitive file
is read, and no arbitrary executable is invoked. Rejected discovery must
not start a source compile, link or stale program execution. Restoring the
actual legitimate staged SDK selection must again perform a real
build/link/run to 42. Exact source-stage diagnostics and all actual
successful/failed process actions are retained.

Observed discovery, Native compile/link and app invocation counts are
collected from actual process traces. Monotonic complete elapsed time
includes discovery, refuses, restorations and receipt processing; not an
isolated performance baseline or unsubstantiated optimization claim.
Pure guard units are not actual SDK discovery or execution evidence.

Reproduce:
    python3 tests/s15_native_sdk_discovery_unit.py
    python3 tests/s15_native_sdk_discovery_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual final independent SDK discovery dogfood passed (runner exit 0)
with the same shared actual CXC/CX production artifacts. The legitimate
fixture prefix contained the real copied current driver, documented
minimal metadata and sysroot. Both actual direct inspection and canonical
CX toolchain show reported the accepted Native layout and current
capabilities, with manifestBytes=256, driverBytes=64 (bounded ELF header),
and pathProbes=17 for this deeper actual prefix. The initial independent
fixture had mistaken the bounded header count for total executable file
size; that assertion was corrected to the actual bounded-header work
contract, retaining exact same-file/component/target/capability checks.

The actual source-only default CX build and run used the discovered driver,
with real two-TU Native Strict/runtime/ABI/machine evidence and internal
link facts, and returned 42. Four confirmed actual direct and CX negatives
were rejected without source compilation, linking or stale app execution:
- known canonical target windows-x64-gnu: the direct inspector reports
  unsupported Native SDK target: windows-x64-gnu; CX reports
  cx[blocked] no native executor for windows-x64-gnu on linux-x64;
- missing driver component record: native SDK driver component is missing;
- mismatched target triple: native SDK manifest triple mismatch;
- controlled escaping sysroot component path: native SDK manifest sysroot
  mismatch, before opening any outside component.

Each actual refusal was followed by restoring the known legitimate SDK
descriptor or target and a real fresh Native build/link/run returning 42.
No fallback, installation, external SDK header or library consumption
occurred. Actual observed total process work: 15 SDK inspect invocations,
43 selected-driver invocations, 12 Native source compiles, six internal
links and five actual app invocations. Actual monotonic inner workflow
elapsedSeconds=4.087090804 seconds and independent outer wall time
4.186194462 seconds; these include the real discovery, refusal, restoration
and tracing work, not an isolated performance benchmark or claimed speedup.
The initial malformed target spelling was changed to the real canonical
unsupported target, and its exact actual CX boundary diagnostic retained.

 Current scope remains deliberately
restricted to explicitly supported target/component discovery, not
unverified cross-target/compiler/library compatibility or full Strict.

Primary reference for explicit host executable, target/sysroot and target
artifact separation:
- https://clang.llvm.org/docs/CrossCompilation.html
- https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html
