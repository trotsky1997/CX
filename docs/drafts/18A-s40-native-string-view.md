# S40 — ordinary Native string views

## Current coverage

The ordinary Native view shares code across char, wchar_t, char8_t,
char16_t and char32_t. Extents count original code units, including
embedded zeros. The checks use the UTF-16 surrogate pair, UTF-32
scalar and UTF-8 bytes for the same character. No conversion between
encodings occurs when taking a view. The caller keeps the source alive.

The initial wide and throwing-at examples now compile. Their original
inputs remain unchanged. A custom traits specialization, a null literal
and a constant-expression out-of-bounds access still fail compilation.
The runtime checks in the CXC string predicate fixture catch
std::out_of_range for both narrow and wide accesses. They use the
same typed exception provider as substr. Its diagnostic text still
names substr. The CX formatting workload retains its zero-allocation
requirement and uses the production result.hpp and result_format.hpp.

The direct source check in an isolated Linux x86-64 guest under strace
completed nine invocations, including the existing Strict refusal.
The installed positive check is independent and performs three
invocations.

## Initial char-only measurements

The original cxrt now reaches `support/cx/core/result.hpp:9:2
<string_view>`. Its existing constexpr Error code/domain/operation
functions return literal views; its real format_into builds the four
std::array views and invokes the shared production copy loop. The
new independent fixture includes the actual entire result.hpp and
exercises those real functions (no stand-in Error or fake parser).

The selected finite source `<string_view>` wrapper and
`cx/native_string_view.hpp` implement the genuine char-only
basic_string_view specialization. The exact existing selected string
char_traits declaration/specialization moves into shared
`cx/native_char_traits.hpp`; both real owning string and view use that
single type, with unchanged owning string logic. The literal pointer
constructor is constexpr with a caller-live NUL-terminated sequence
precondition, while explicit length preserves binary bytes including
embedded NUL and high bytes. Null/count and PTRDIFF bounds are checked
before use, zero-size/default operations avoid null pointer arithmetic,
index and prefix/suffix standard preconditions use the existing contract
trap action. The explicit try_read, try_from, try_substr and prefix/suffix
try forms preserve prior output on refusal. Substring count is clamped
to the residual, as for valid standard substring semantics;
no typed throwing at()/substr() is advertised before actual
out_of_range support. No wide/generic Traits, implicit borrowed owning
range, generic range API, blanket Strict or pointer provenance proof.

The genuine entire Error consumer covers four actual ErrorCode values
and all twelve CoreOperation values; five capacities each, 240 real
format_into calls, expected required/written byte sizes and all
15,360 destination byte comparisons (including unchanged suffix).
The separate explicit binary view checks 42 substring cases and
42 rejected one-past-end reads, preserved outputs on excessive start,
null/huge extent and prefix/suffix failures, and unsigned-byte comparison.
Five constexpr assertions consume the real view/Error API. The actual
selected empty owning string shares char_traits identity and direct
explicit view of its live data; no owning allocation workload.
Actual successful target rc42 must have no allocator syscalls.
Three unsupported compile controls (null literal, wide character,
unimplemented throwing access) and Strict refusal must preserve prior
ordinary artifact/dependencies. Direct source-only selected wrapper /
actual shared header, installed gate positive-only after actual direct
verification. No host fallback, no actual cxrt full compilation claim
until the original frontier is retried. S40 G1 only.

The first genuine current source-only compilation refused at
`native_char_string.hpp:86:54` because the finite owning string's
concurrently selected real integer formatting path uses typed
`bad_alloc`, while this fixture passed `-fno-exceptions`.
The initial actual raw remains in `/evidence/S40/receipts/native-string-view-direct/`
(outer 2.924115221 s). Only the direct fixture's compilation context is
corrected to the actual exception-enabled selected runtime; product code
and the actual positive/negative witnesses remain identical. No first
positive object, link or target is claimed.

## Actual corrected direct gate

The same compiler with real EH-enabled selected runtime passed **7/7**
at **15.036580223 s**. There was no product change after the initial
fixture-context rejection. Actual dependency report: 109,657 bytes,
33 identities, 144 probes; exact source-owned wrapper, implementation
and shared char_traits plus the entire genuine CX result.hpp and
production result_format.hpp. Actual compiler object 34,152 B,
internal executable 16,384 B, six objects, 267 relocations. Actual
Native target rc42 verified 48 Error/operation pairs, 240 actual
format_into calls and 15,360 destination byte comparisons, 42 binary
substring cases and 42 rejected one-past-end index operations.
No actual target mmap or brk call. The genuine selected empty owning
string shares one char_traits type and was included in the same
translation unit.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 3.062327353 s |
| Internal Native link | rc0 | 5.564567661 s |
| Native executable | rc42 | 0.015310041 s |
| Null literal constructor | rc1, null_refusal.cpp:2:29 use of a deleted function | 0.855277331 s |
| Wide character view | rc1, wide_refusal.cpp:2:44 variable of incomplete type | 0.949838836 s |
| Unavailable typed throwing access | rc1, throwing_refusal.cpp:2:51 no member of that name | 0.755884395 s |
| Unsupported Strict source | rc1, char_traits_core.hpp:12:1 CXN0001 unsupported class declaration outside checked fixed scalar-field object scope | 3.416110243 s |

Every actual refusal checked the prior ordinary object/dependencies
unchanged; no invalid target was executed. Five real compiler calls,
one internal link and one Native target, 4,951,367 trace bytes, no external
IP or foreign executable. Exact raw corrected direct
`/evidence/S40/receipts/native-string-view-direct-final/` and
`/evidence/S40/native-string-view-direct-final.{log,time}`.
The first actual missing EH context is kept separately above.
No installed-string_view or original cxrt closure success is claimed
before the matching selected install and distinct positive-only gate.
Full Native Strict self-bootstrap remains blocked.

### Actual selected install and canonical include correction

The first installed-only compilation genuinely refused because
`freestanding-string/include/cx/owned_char_storage.hpp:5:2` still
used a relative include of char_traits_core after its one canonical
physical identity moved to freestanding-headers. Raw
`/evidence/S40/receipts/native-string-view-installed/` (outer
1.668011524 s); no link/target. The actual package owner corrected that
one include to the canonical selected path, without duplicate physical
headers or semantic change. The matching installed positive gate
then passed **3/3** in **4.328178279 s**, compile 1.703278676 s,
internal link 2.400021803 s, actual Native rc42 0.010445147 s.
Genuine selected installed dependency identity:
`installed-g1-enum-traits-tuple-view-arena-runtime-canonical/sysroot/usr/lib/cxc/freestanding-headers/include/{string_view,cx/native_string_view.hpp,cx/native_char_traits.hpp}`.
Full actual result.hpp/format helper, 109,660 dependency bytes,
33 identities, 231 probes, ELF object 34,152 B, executable 16,384 B,
six objects/267 relocations; all 48/240/15,360/42 boundary predicates
verified, zero allocation syscalls. Three actual executions,
2,150,307 traced bytes, no external IP or foreign executable. Raw
`/evidence/S40/receipts/native-string-view-installed-canonical/` and
`/evidence/S40/native-string-view-installed-canonical.{log,time}`.
No repeated negative or source overlay.

The original cxrt now crosses string_view and reaches the next actual
`support/cx/safety.hpp:3:2 <concepts>` dependency. This closes only the
selected char view prerequisite and the original distinct CX ABI
preprocessing path; full Strict self-bootstrap still has zero
successful generations.
