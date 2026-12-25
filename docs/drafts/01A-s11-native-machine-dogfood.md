# S11 default Native Strict encoded machine and relocatable object dogfood (draft)

The independent two-source package uses ordinary CX build/run without
selecting another compiler, standard library or external SDK. Each compiled
TU defines a real scalar function with a bounded loop, conditional branches
and a data-dependent assignment. Its caller invokes it with two different
inputs, checks the two actual results (42/17 in main), and returns the
observed first result. The auxiliary TU is independently compiled, has its
own distinct function and call witnesses, and is part of the real internal
Native link; no cross-TU call is claimed.

The actual mode is C++26 with each real Native compiler invocation's single
`-std=c++26` argument, and the published per-TU current
`native-machine-scope-v1` safety policy in mode 1. Prior mandatory typed,
lifetime, CFG/LowIR, source/runtime and constant-only function facts remain
required, with actual machine/object validation true, real positive machine
function, instruction, code byte, branch, relocation, section, symbol and
MIR counters and actual prune work. The report's objectBytes must equal
the exact emitted file size. No assumed equality between source functions,
optimized machine functions and pruned functions is imposed.

In addition to that producer report, a narrowly scoped read-only fixture
ELF observer reads the actual generated per-TU files. It verifies little
endian ELF64, ET_REL, EM_X86_64, in-bounds file-backed sections and symbol/
relocation tables, actual nonempty executable-section function extents, and
two distinct real direct-call displacement relocations in each known caller
to its actual defined callee. The x86-64 relocation is a PC-relative call
with an actual emitted E8 opcode at the displacement, appropriate
end-relative addend, and bounds inside the caller. It records actual
object/executable-section bytes, section/symbol/relocation counts, caller/
callee sizes and exact direct-call offsets/types/addends, not synthetic
machine-code estimates. Actual accepted objects and safety sidecars are
preserved in the trace receipts; the actual two separately emitted objects
are passed to the real CXC native internal linker and the actual executable
returns 42. No external compiler or system linker is allowed.

The same-path negative source cases cover unproved signed runtime
arithmetic, an uninitialized merged scalar, and an invalid runtime division
form. These are actual typed safety refusals, not claims that a malformed
object was generated or executed. Each must reject with the actual source
diagnostic, leave no rejected object/accepted sidecar, no internal link,
and no stale program invocation. After each, the original source is
restored, actually rebuilt, linked and run with exit 42. Physical invalid
machine/relocation/object forms are separately exercised by the producer's
validator units. The pure reader negative tests use only inert malformed
header data in memory: no generated corrupt executable, no link, no
execution, and no object-byte mutation of the real artifacts.

Observed actual process-tree compile, internal-link and app counts and
actual producer/reader object and machine work metrics are recorded in the
same instrumented workflow. Monotonic elapsedSeconds includes tracing,
valid builds, genuine failures and restoration; it is not an isolated
benchmark or an unsupported optimization claim. Synthetic unit values are
contract checks, not actual execution evidence.

Reproduce:
    python3 tests/s11_native_machine_unit.py
    python3 tests/s11_native_machine_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending. Earlier S01–S10 fixture source contracts are
retained; current proof consumers refer to the sole S11 scope and mandatory
actual machine/object fields. No new ABI, linker model, or general target
support is claimed, and `fullStrict=false`.

Primary specifications for this narrowly observed representation and opcode:
- https://gabi.xinuos.com/elf/02-eheader.html
- https://gabi.xinuos.com/v42/elf/03-sheader.html
- https://refspecs.linuxfoundation.org/elf/x86_64-SysV-psABI.pdf
- https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-2a-manual.pdf
