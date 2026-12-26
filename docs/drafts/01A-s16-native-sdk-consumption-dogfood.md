# S16 actual installed minimal Native SDK consumption dogfood (draft)

The independent fixture installs the actual current CXC Native SDK in its
own new isolated prefix by invoking the actual stage installer:

    python3 sdk/install_native_minimal.py --compiler ACTUAL_CXC --root ACTUAL_NEW_PREFIX --target linux-x64 --json

The installer uses the real current Native producer for two runtime
objects (memory.obj and string.obj), packs their genuine indexed archive
in-process, and emits its original accepted cxc.native-sdk-install.v1
receipt. Actual installed bytes, runtime object bytes, eight header files,
two archive members, selected driver/root/sysroot/archive and original
discovery are checked. No fake header/archive, host compiler/assembler/
linker, old seed, empty runtime archive, compatibility shim or file hashes
are used. Only the isolated test prefix is installed; no machine-wide SDK
is changed.

Actual discovery from canonical CX toolchain show and build compiler data
requires the accepted current documented native-minimal schema,
native-sdk-layout-v1, canonical Linux x64/ELF64/ABI/pointer information,
same actual driver, in-process frontend/linker/runtime, exact sysroot
directory, headers now available as its real usr/include directory and
libraries now available as its real usr/lib/libcxrt-minimal.a archive.
The eight actual standard headers are limits.h, stdint.h, stddef.h,
string.h, climits, cstdint, cstddef, cstring. Work records actual manifest
bytes, bounded driver header bytes, positive path probes, header count,
archive bytes and decoded archive members. The S15 previously deferred
driver-only layout is now explicitly incomplete and rejected, not
preserved as a competing current SDK profile. Historical S15 release
remains unchanged; its current independent discovery regression moves
to the real installer and current component contract.

## Independent installed source-only Strict user

Each real source includes the installed cstdint and climits headers and
actually uses their fixed-width std::int32_t/std::uint32_t aliases and
UINT32_MAX/INT_MAX macros. The typed function selects one result for the
unsigned maximum and another for a different operand; actual checks of
both results, exact 32-bit width and signed bound must succeed before
main returns observed 42. The auxiliary TU is separately compiled and
linked, not a claim of cross-TU Strict proof. All prior runtime/noexcept,
ABI, machine, object and LowIR/CFG safety facts remain required.

The actual compiler and linker command must both carry only the explicit
accepted installed SDK sysroot. Successful file-open observations are
bound to actual CXC compile process identities, not merely manifest or
command strings: the real installed C and C++ header paths must actually
be opened by each TU, and no host header lookup may substitute them.
Both independently emitted objects are passed to actual CXC internal
linker, which must actually open the SDK runtime archive. The accepted
link proof sdkScope=native-sdk-installed-v1 must record the canonical
sdkRoot/sdkSysroot/sdkRuntimeArchive, two genuinely decoded SDK members
and zero selected members for this source-only scalar case. Actual
linker/image and source proof retained, actual application run returns
42; no assumption of full SDK or arbitrary Strict support.

## Separately labeled ordinary Native runtime component consumption

An explicit ordinary Native user source includes the real installed
cstddef/cstring headers (and actual C headers they expose), obtains actual
memmove and strcmp function addresses, copies an array and performs an
overlapping move, and checks the resulting string bytes before returning
42. Its actual CXC source compile uses the same selected installed prefix,
then its separate actual .obj is linked through real cxclinker with the
same installed SDK sysroot. Actual opened SDK archive, accepted link
proof and two selected archive members demonstrate the memory/string
runtime closure. This is explicit ordinary Native only, not a retry or
fallback after a rejected default Strict program, and no general pointer
or string Strict proof is claimed. No external compiler/linker or foreign
headers/libraries are used.

## Actual controlled installed component failures

Run the same project after each fixture-only SDK change:
- missing real installed cstdint: temporarily move the actual file;
- unsafe runtime archive path: move the genuine archive into the
  fixture-owned outside directory and supply a symlink, then restore;
- mismatched cstdint component kind in the installed descriptor;
- obsolete incomplete driver-only descriptor without the required
  installed components.

Actual direct CXC inspection and actual CX run both must reject with the
corresponding component/manifest diagnostic before compilation, linking
or any old executable invocation. Every failed update is restored to its
genuine prior installed files/descriptor and actually recompiled,
internally linked and run with exit 42. Nothing outside the fixture root
is touched and the unsafe link points only to its own genuine held file.
No hash is computed; the actual installed paths and component checks
are the contract.

Actual installer action counts and elapsed time, actual per-compile
header opens, archive opens, original link and SDK proof counters,
discovery/compile/link/app action counts and monotonic action/workflow
times are recorded from the same real processes. Ordinary and Strict
actions remain separate. Pure unit values are guards, not actual install
or execution evidence. Timings are not isolated performance baselines or
unsupported optimization claims.

Reproduce:
    python3 tests/s16_native_sdk_consumption_unit.py
    python3 tests/s16_native_sdk_consumption_cli.py --cx ACTUAL_CX --cxc ACTUAL_CXC --installer ACTUAL_INSTALLER --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending. Scope is the supported minimal installed
SDK and actual native runtime closure only; no S17 modules, full C++ library
or general Strict claim.

Primary references:
- https://eel.is/c%2B%2Bdraft/cstdint.syn
- https://clang.llvm.org/docs/CrossCompilation.html
- https://clang.llvm.org/docs/ClangCommandLineReference.html
