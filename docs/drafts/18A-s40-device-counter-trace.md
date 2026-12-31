# S40 — actual CXC decimal device-counter boundary

The unmodified parsing body previously local to `dev/cxc.cpp` now lives in
`dev/src/support/device_counter.h`, with the actual driver using the same
function. Its selected dependencies are the actual owned Native `<string>`,
`<cstring>` and `<limits>`. The independent consumer compiles the very same
helper, never copies/reimplements the decimal parser. This is a scoped
ordinary Native C++23 prerequisite for the full original source, not a
Strict proof of strings or ULL division and not a self-bootstrap generation.

The original overflow rule checks `(max-digit)/10` before each multiply/add.
The 24 authored actual input checks include 12 accepted and 12 rejected:
zero, leading zeros, the exact ULL maximum and adjacent values, overflow
after 19 and 20 accepted digits, long repeated digits, absent/empty fields,
first duplicate field, accepted space/CR terminators and rejected newline,
suffix, sign and embedded NUL. The caller checks the actual value on *every*
case, including the actual partial prefix on overflow and malformed suffix,
zero after a found field without digits, and unchanged prior output on
missing field. The existing function is explicitly not transactional for
every failure. No new arithmetic proof is claimed.

Run `tests/cx_s40_device_counter_trace_cli.py` with the exact matching installed
CXC, `--cxc-root` pointing to the actual shared S40 source, and a private
receipt directory. Its observer requires actual selected-header dependency
facts, real ELF object, internal `cxclinker` accepted executable, target
exit42 only after all comparisons, and an actual unsupported Strict
refusal preserving the prior ordinary object and dependency bytes. Process
trace distinguishes compiler/linker/target and refuses external program
execution or external IP connections. Actual measured values pending the
sole coordinated shared SDK candidate. No host fallback, S41 work or
full-source self-host claim.

## Actual coordinated first run

The exact installed combined SDK `installed-limits-array-counter-runtime`
compiled and executed this shared production helper. The independent gate
passed **4/4**, elapsed **8.626050404 s**, without rebuilding any earlier
gate:

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary Native selected compile | rc0, ELF object 18,592 B | 2.286424658 s |
| Native internal link | rc0, ELF 12,288 B, six objects, 165 relocations | 2.841479059 s |
| Real Native executable | rc42, all 24 actual result/value checks matched, 12 accepted / 12 refused | 0.040425137 s |
| Unsupported Strict source | rc1, prior object and dependency bytes unchanged | 3.183922171 s |

Actual accepted dependency record: 75,342 input bytes, 22 physical input
identities, 131 probes; it includes the original shared production helper
under `cxc-source/dev/src/support/device_counter.h` and the selected installed
`sysroot/usr/include/cstring`,
`sysroot/usr/lib/cxc/freestanding-headers/include/limits` and
`sysroot/usr/lib/cxc/freestanding-string/include/string`. The runtime target
made 24 actual mmap and 24 munmap calls, not inferred allocator counters.
Actual Strict rejection starts in installed char_traits_core.hpp:12:1
(CXN0001 unsupported, class declaration outside checked fixed scalar-field
object scope) and type_traits_core.hpp:8:19 (CXN0001 unsupported, template
parameter outside native basic type substitution), among retained diagnostics;
this is not a claim that the ordinary ULL expression itself was fully proved.

Actual separate process traces comprise two compiler invocations, one
internal link, one target, 2,929,843 traced bytes, no IP connect and no
foreign executable. The exact audit retained raw per-PID traces, events,
dependency JSON, link proof and full Strict refusal. Raw
`/evidence/S40/receipts/device-counter-independent/`,
`/evidence/S40/device-counter-independent.log` and `.time`.
Only this prerequisite passed; full production Native Strict bootstrap
remains blocked and zero successful generations are asserted.
