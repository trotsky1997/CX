# S40 — selected Native Linux physical-memory query

Status: isolated real source, unit/instrumentation and draft prepared.
No new compilation, runtime, installation or product acceptance yet.
The previous changed original cxrt native affinity reduction reached
actual <unistd.h> at cxrt.cpp:16:2, exact CP29 3.057653679 s one
Native compile refused, no object/link/target.

## Scope and ABI

The original measure() uses sysconf(_SC_PHYS_PAGES) and
sysconf(_SC_PAGESIZE), multiplies checked page count and page size,
keeps 4096 MiB fallback if unavailable, then applies actual cgroup
limit/usage logic. Native Linux needs only total usable system
main-memory size, not generic sysconf, free memory, arbitrary syscall
facility or <unistd.h> facade. Linux kernel
[sysinfo UAPI](https://github.com/torvalds/linux/blob/master/include/uapi/linux/sysinfo.h),
[x86-64 syscall table](https://github.com/torvalds/linux/blob/master/arch/x86/entry/syscalls/syscall_64.tbl),
and [sysinfo(2)](https://man7.org/linux/man-pages/man2/sysinfo.2.html)
define the Linux ABI and units: totalram represents the usable
main memory in units of mem_unit, returned on successful query.
This is the guest/kernel namespace's observed system capacity,
not the physical Windows host RAM or cgroup residual.

The new real provider `sdk/runtime/native_physical_memory.cpp`
uses the existing actual internal kernel ABI and one synchronous
sysinfo(99) query to owned, initialized aligned stack storage.
Private exact x64 LP64 packet: size112, align8, totalram32,
procs80, pad82, totalhigh88, freehigh96, mem_unit104. Actual static
asserts pin these and sizes of relevant scalar types; the kernel's
complete write fits that exact storage. No raw output pointer in
the public API, no allocation, no memory touching/probing, no
host libc. Use response only on kernel rc0. Same production
private helper checks nonzero total/unit before division and bounds
total <= U64_MAX/unit before multiplication. Return zero on failure,
zero fields or overflow; no partial result. The selected public
`<cx/native_physical_memory.hpp>` declares a single C ABI
`cxcrt_physical_memory_bytes() noexcept`, actual Linux x64 Native
freestanding profile required. Unknown profiles refuse. It does
not assert all memory is free or available to this process.

Actual original CX Native measure branch calls the selected provider
once, uses nonzero result, otherwise leaves prior conservative
4096 MiB default, then preserves existing real cgroup limit/usage.
The explicit Hosted maintenance branch retains original sysconf
and checked multiplication (not a runtime fallback), Windows
branch untouched/not verified. No generic POSIX header. SDK owner
will package exact separate real provider member in existing combined
selected freestanding-platform component, keeping existing platform
scope/requirements and exact physical validator.

## Actual gates planned

`tests/cx_s40_physical_memory_cli.py` direct on matching current
installed Native compiler uses actual task-owned new provider source
with real source ABI/kernel header, one actual provider compile,
one fixture compile and internal link, actual target execution.
Direct fixture includes the same private production arithmetic
helper, 14 actual normal/zero/limit/overflow boundary calls, no
large memory allocation or artificial benchmark. Exact true physical
kernel query returns bytes; real binary8-byte witness to stdout
through genuine existing selected unbuffered stdio. The observer
compares kernel sysinfo actual trace totalram*mem_unit to exact
returned 64-bit numeric witness, requires one genuine successful
syscall, actual8 written bytes, zero mmap/munmap/mremap in target,
and exact physical provider symbol/relocations without allocator
references. No independent syscall with invalid pointer or
artificial OS error injection; pure zero/overflow tests verify
guarded arithmetic. Actual Strict negative on the real provider
must preserve prior physical object/dependency receipt and report
unsupported; no broader pointer/kernel/unsigned arithmetic proof
claimed. Test failure preserved, no automatic retry.

After matching physical installed package, installed positive uses
real selected SDK header/archive only, no CXC source overlay or
repeated direct arithmetic/Strict negative. Actual selected archive
two decoded members with only new physical-memory member selected,
one actual query/witness and physical no-allocation assertions.
Then one distinct genuine original cxrt canonical source probe with
matching selected SDK/manifest flags; preserve any next actual
whole-source blocker. This is only current S40 scope, no generic
unistd/sysconf or full Native Strict/selfhost claim.

## Actual CP29 direct current-provider gate

Matching actual current CP28 alias compiler and exact current
source, first actual gate PASS5/5, outer2.826783582 s. Raw
`/evidence/S40/receipts/native-physical-memory-direct`.
Provider .338671383 s, actual1208 B ELF object, four real
dependencies3230 B and three probes, one global function
cxcrt_physical_memory_bytes (199 B at0), local kernel (106 B
at0xd0) and local checked helper (43 B at0x140). Actual .text363 B,
align16, exactly seven sections: null/text/rela.text/symtab/
strtab/shstrtab/note.GNU-stack; two local PLT32 relocations with
addend-4, 0xa8→kernel and0xc1→checked helper. No external imports,
allocator relocations, data/TLS/group material. Actual fixture
.563352858 s, object2296 B, 7835 input bytes, 10 identities,
17 probes. Actual link1.044938184 s, physical image24704 B,
10 objects, 310 relocations, 25 decoded and seven selected
archive members; existing platform archive decoded1, selected0
(the new real direct provider object explicitly linked).
Four actual Native compiler actions plus one target, 5134
trace bytes. Actual target42 .026940998 s completed all14
direct shared-helper minimum/zero/maximum/overflow cases.
One actual sysinfo packet reported totalram14493286400 and
mem_unit1; exact 8-byte actual witness returned14493286400
and actual8 written bytes. Zero actual mmap/munmap/mremap
allocation calls. These are observed usable Linux guest/kernel
bytes, not Windows host capacity, cgroup residual, or an
allocated test region.

Actual new Strict refusal .558303261 s rc1: first
native_physical_memory.cpp:10:1 CXN0001 class outside checked
fixed scalar-field object scope, later private helper actual
typed scalar scope refusals. Accepted provider object and
dependency receipt preserved byte-for-byte. No broad proof
coverage claimed. Exact physical validator inputs provided to
SDK package owner; no direct repeat. Matching new installed
selected archive gate and actual original cxrt probe remain.

## Actual CP29 matching installed positive

Matching new actual
`installed-g1-cp29-constant-exception-memory-runtime` positive
gate first PASS3/3 outer2.243198967 s, raw
`/evidence/S40/receipts/native-physical-memory-installed`.
Actual fixture .867239581 s and object1024 B, dependencies7260 B,
9 identities, 33 probes. Actual selected physical
freestanding-platform/include/cx/native_physical_memory.hpp
555 B was read, no private source/helper overlay. Internal link
1.143260797 s, physical image24704 B, ten objects, 295 relocations,
26 decoded/eight selected archive members overall; actual
freestanding-platform archive two real members decoded and only
one selected. Actual target42 .018106159 s with one kernel packet
totalram14493286400, unit1, exact actual returned/written8 B
witness14493286400. Actual trace solely target exec, sysinfo,
write8, exit_group42 and exit42; zero mmap/munmap/mremap.
Total2465 traced bytes across three actual actions, no direct
provider recompilation, arithmetic or Strict negative repetition
in this installed gate. This is the real selected Native physical
memory capability, not a broader POSIX/Strict scope.

## Actual original required cxrt after selected RAM

The next single genuine required original action (matching CP29
selected SDK, actual manifest C++29 Strict Native Linux freestanding)
crossed the earlier <unistd.h> header refusal. Actual raw
`/evidence/S40/receipts/cxrt-selected-physical-memory-frontier`:
compile18.193720578 s, outer18.698157279 s during concurrent wave,
actual rc1, complete single semantic diagnostic "undeclared name"
at cxrt.cpp:41:43 with inclusive written-token range41:43..45,
the existing std::fscanf call for cgroup decimal limit. One actual
Native compiler, no object/link/target. This is the real next
selected source dependency, not a missing physical-memory provider.
Original cgroup behavior remained present, not skipped or replaced
with guessed data. Prior actual installed physical system-memory
witness accepted as scoped above. No repeated original probe,
whole-source Strict product or selfhost acceptance.
