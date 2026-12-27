# S40 scoped actual private scalar TLS Native Strict proof

This is one concrete compiler/runtime proof step required by the
actual S40 production dependency frontier, not a completed self-host
or a general thread/errno proof. Existing x86-64 SysV Native static
TLS initial-thread runtime and physical ELF linker are reused.
Primary references: [ELF TLS](https://refspecs.linuxfoundation.org/elf/gabi4+/ch5.pheader.html)
and [AMD64 psABI](https://gitlab.com/x86-psABIs/x86-64-ABI).
The bounded actual source/runtime scope is private namespace-scope
static thread_local constinit scalar i32/u32, exact literal init,
direct full-width loads/stores, no escaping address, nontrivial
object, unknown thread, external linkage or module group semantics.

Independent exact ordinary C++ source uses four distinct private
TLS variables, two initially nonzero and two zero. Verify the
four initial values, then 16 rounds of four direct literal writes
and separate direct reads. Actual 64 writes and 68 reads, all
source assertions must succeed for target42. Real Strict proof
requires four admitted declarations and four physical regions,
exact source read/write checks, actual physical address and
relocation checks, ABI/LowIR/machine/object validated, no unsafe.
Independent ELF64 x86-64 relocatable reader verifies actual four
local STT_TLS symbols, each 4 bytes in SHF_TLS sections, actual
R_X86_64_TPOFF32 relocations targeting all four typed symbols.
Do not infer arbitrary TLS safety from a storage extent.

Actual internal cxclinker proof must validate input/image and
actual static TLS startup; inspect real PT_TLS segment size and
alignment in the executable and compare actual linker file/memory
bytes, record actual block bytes and relocation application work.
Actual traced target must exit42 and execute one successful
arch_prctl(ARCH_SET_FS, ...) initial-thread setup. No external
compiler or network; actual compile/link/run times and physical
artifact bytes, actual process/syscall counts.
Distinct external TLS declaration must fail the actual narrow
source proof, with precise unsupported original source location,
prior accepted object bytes unchanged; no negative target run.
No claim the actual freestanding errno's raw TLS address export
or arbitrary thread lifecycle is Strict. Only this direct scalar
scope is asserted. Shared actual compiler build/gate pending.

## Measured actual unchanged fixture, after scoped machine proof correction

Initial genuine Native Strict compile rejected rc1 in 0.146443756 s
(trace53,216 bytes), CXN0001 at machine main byte0, no accepted
object/link/target. The exact same authored source was inspected
once through actual ordinary Native O0 emission (not a safety
acceptance or substitute): real ELF8,064 bytes, original .text
disassembly begins FS:0 to r10, add with R_X86_64_TPOFF32 for the
specific private symbol, then direct folded 32-bit immediate compare
against (r10); actual relocation table has 132 TPOFF32 entries.
The raw ordinary emission command/disassembly/relocations remain
separate from both Strict receipts. This diagnosed the actual
folded-memory compare shape not covered by the first narrow machine
proof. The scoped correction admits the validated existing folded
direct access form, not arbitrary memory/register/address escape.
No fixture weakening or representative replacement.

Final fresh actual Native compiler core kit and unchanged independent
fixture PASS4/4, outer 1.808881769 s. Strict actual declaration
checks4, physical regions4, source reads68/writes64, actual LowIR
reads68/writes64, address checks132, relocation checks132.
Zero unsafe/errors, ABI/LowIR/machine/object validated; actual one
function, CFG205 blocks/537 instructions, 538 nodes/537 edges,
538 node evaluations/537 predecessor reads, one round;
602 machine instructions/606 MIR, 3,690 machine code bytes.
Actual compile 0.526014438 s. Real ELF64 object10,704 bytes,
four distinct local STT_TLS symbols, each 4 bytes; TLS PROGBITS
8 bytes (private_i/private_u), NOBITS 8 bytes (zero_i/zero_u).
Actual TPOFF32 relocation table 132 entries, precisely 33 per
private symbol. Actual native internal link 0.546430397 s,
2 link objects/146 relocations, 132 TLS relocation applications,
executable8,200 bytes; actual PT_TLS offset8,192, file8/memory16
bytes, alignment8, static TLS block32 bytes, real startup true.
Target exit42 in 0.021401088 s, exactly one successful target
ARCH_SET_FS initial-thread setup, all initial and 64 subsequent
typed value checks passed in the actual executable.

External TLS actual refusal rc1 in 0.404217971 s:
CXN0001 unsupported true at external_tls.cpp:2:1, "thread-local
object lacks checked private constant scalar TLS coverage", plus
CXN0001 at 3:21 "untracked or nonlocal scalar read". Previously
accepted object bytes preserved; no negative target run.
Final combined trace208,687 bytes covering precisely two CXC
compile invocations, one internal link and one target; 132 openat,
85 read, 228 newfstatat, 192 readlink, 72 mmap, 22 brk, four
arch_prctl (host setup on each compiler/link and one real target
setup); no connect, getdents64, statx or external compiler.
Initial refusal and ordinary diagnostic inspection are separate
actual records, not included in final accepted gate counts.
No broad errno-address/unknown-thread/module safety or completed
production self-bootstrap is claimed.
