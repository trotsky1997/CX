# S40 — finite actual Native non-owning span dependency

## Current ordinary Native coverage

The C++20 const-array constructor accepts a temporary array for a
read-only view. The array lives to the end of the full expression.
The view does not extend that lifetime. The runtime fixture sums the
first and last values inside that expression. The original
`rvalue_refusal.cpp` input is retained as a compile-positive control.
`mutable_rvalue_refusal.cpp` separately checks that a writable view
cannot bind to the temporary. With driver b2155aedf67b6504 an isolated
Linux x86-64 guest ran the direct and installed checks under strace.
The direct check passed eight invocations and the installed check
passed three. The historical results below refer to the initial subset.

## Initial implementation and measurements

The real original cxrt after the selected expected prerequisite stops at
`support/cx/core/result.hpp:7:2 <span>`. Its `Error::format_into(std::span<char>)`
copies the available prefix of four stable pieces, reports written and
required bytes, does not append a NUL, and preserves unused bytes.
`bounded.hpp` also needs fixed extent indexed access and checked residual
slicing via `std::span<Element>(data,size).subspan(off,cnt)`. The exact
production copy loop has been extracted without changing its operations,
into the shared `support/cx/core/result_format.hpp`, and the actual
Error format caller still invokes it using its existing parts and counts.
The test uses the actual same copy loop with four spans of caller-owned
characters rather than pretending the still-missing string_view header.

New source-owned `<span>` wrapper and `cx/native_span.hpp` implement a
finite genuine non-owning view for bounded trivially copyable element
types. Lvalue C arrays and actual selected std::array enforce compatible
element constness and fixed extent; rvalue owning std::array is deleted.
Raw pointer/count construction has an explicit live-contiguous-extent
caller contract; actual null/nonzero, fixed mismatch and size/byte
overflow checks are performed before access, not a fabricated general
pointer provenance or lifetime proof. No allocation or ownership
transfer. Index access and subspan enforce the existing checked-contract
trap action on invalid preconditions; the explicit nonthrowing
`try_at`, `try_subspan` and `try_from` controls return false without
touching output. Residual bounds precede pointer arithmetic; null empty
views and empty tails work without null arithmetic. No arbitrary ranges,
proxy iterators, byte reinterpretation, reverse iterators or full
standard facility claim. Dynamic pointer/aggregate lifetime proof is
outside current Strict; ordinary Native bounded operation only.

The direct gate checks exact 45 legal subspans (36 nonempty), 45
one-past-end rejected index lookups and 45 rejected excessive residual
slices with preserved results; distinct null, huge count, mismatched
fixed extent and offset>size rejection; real mutable/readonly array
borrows. It invokes the genuine production format loop at all 33
capacities 0..32, checks each written byte, exact required26 and intact
suffix. Actual native target returns42 only after every check; no
allocator syscall. Additional actual compile refusals remove const,
borrow temporary owning array, and mismatch fixed extent; Strict
refuses unproved general view operations. Prior accepted ordinary
object and dependency bytes must remain unchanged. The selected
actual source-only direct gate uses one compile/link/target and four
negative compiles; the same runner has a later explicit installed
positive-only route with no CXC source header overlay. Actual results
and timings pending. S40 G1 only; no full bootstrap claim.

## Actual current source-owned gate

The first direct gate passed **7/7** with outer **7.743374899 s**.
The actual ordinary dependency receipt records 22,656 bytes,
10 identities and 30 probes including the source-owned span wrapper,
implementation, actual selected array and the real CX production
`result_format.hpp` helper. The actual internal linker accepted an ELF
object 24,856 B and executable 12,288 B, two objects and 114 relocations.
Target rc42 confirmed all 45 valid slices (36 nonempty), 45 refused
one-past lookup and 45 refused residual slicing cases with preserved
outputs, the separate error guards, and all 33 production copy
capacities (required 26 bytes) with exact byte/suffix checks.
The target made no mmap or brk call.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 0.724923384 s |
| Internal Native link | rc0 | 1.670175864 s |
| Native executable | rc42 | 0.010085243 s |
| Const-removing construction | rc1, const_refusal.cpp:4:20 no viable function for the call | 0.701139151 s |
| Temporary owning array borrow | rc1, rvalue_refusal.cpp:3:26 use of a deleted function | 0.864869745 s |
| Fixed mismatch | rc1, fixed_refusal.cpp:4:22 no viable function for the call | 1.072043860 s |
| Unsupported Strict source | rc1, array.hpp:17:19 CXN0001 unsupported template parameter outside native basic type substitution | 2.344881677 s |

Every refusal checked prior ordinary object and dependency bytes
unchanged. Five real compiler invocations, one internal link and one
actual Native target, 3,986,620 trace bytes, no foreign executable or
external IP connect. Exact raw
`/evidence/S40/receipts/native-span-direct/` and
`/evidence/S40/native-span-direct.{log,time}`. Selected installation
and original cxrt retry remain separate actual gates; no additional
direct repetitions or full Strict self-bootstrap claim.

### Actual selected installation

Installed positive-only scope passed first **3/3**, **3.363242997 s**
outer: compile 0.933497682 s, internal link 2.220396559 s,
Native target rc42 0.009350494 s. Actual selected header identities were
`installed-g1-span-map-math-runtime/sysroot/usr/lib/cxc/freestanding-headers/include/span`
and `cx/native_span.hpp` with the real production format helper and
selected array. 22,656 input bytes, 10 identities, 45 probes. Genuine
object 24,856 B, executable 12,288 B, two objects/114 relocations,
all 45/45/45 slice/refusal predicates and 33 actual format capacities
verified, no allocation syscalls. Three distinct actual calls,
1,727,703 trace bytes, no foreign executable or external IP connection,
no direct negative repeated and no CXC source overlay. Raw
`/evidence/S40/receipts/native-span-installed/` and
`/evidence/S40/native-span-installed.{log,time}`.

The original cxrt frontier subsequently crossed span and reached the
genuine `result.hpp:9:2 <string_view>` missing selected dependency
(actual 0.896696486 s, outer 1.010552719 s, no object generated).
The selected span prerequisite is verified, not a self-bootstrap
generation.
