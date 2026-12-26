# S40 CP19 — finite genuine Native strong ordering

Original cxrt crossed concepts and genuinely refused at
`support/cx/core/bounded.hpp:11:2 <compare>`. The current actual
Bounded::operator<=> returns std::strong_ordering::less/greater/equal
from ordered comparisons; TextView/Text use the same real category.
The existing Bounded comparison body is shared through
`support/cx/core/bounded_order.hpp` and the actual caller uses that
helper. No replacement toy value or fake compiler category.

The finite actual `<compare>` selected wrapper and
`cx/native_compare.hpp` implement the complete strong_ordering class
with private signed representation, exact distinct const typed
less/equal/equivalent/greater members, category equality, and
literal-zero comparison/three-way relations in both directions.
The real Native frontend resolves these complete typed objects for
ordinary integral <=>. Arbitrary nonzero/runtime-zero integer
operands are not implicitly admitted: the zero-token distinguishes
null pointer constants from runtime integers. A true floating <=>
needs a complete partial category including unordered; it is explicitly
unsupported in this finite scope. Weak/partial and broader library
comparison facilities are not claimed.

The real fixture performs 12 constexpr static checks and 99 signed,
unsigned and ULL boundary pairs, invoking both actual production
Bounded comparison helper and actual compiler integral <=>. Each
checks the true category, six ordered comparisons and their reversed
zero relations, plus each direction's category comparison to zero.
Actual linked Native target42 only after all assertions, no
allocation. Three actual unsupported compile controls (nonzero,
runtime-zero, missing floating category) and the broader Strict
refusal must preserve prior ordinary object/dependencies. Actual
direct selected source header first, installed positive-only route
later. All work CP19/G1, not CP18; no host fallback or full
self-bootstrap claim.

## Actual first source-owned gate (CP19)

The genuine current compiler passed **7/7** first in **5.437423549 s**.
Actual accepted dependencies: 9,861 bytes, six identities and 11 probes,
including the exact source-owned compare wrapper/header and real
production bounded_order.hpp. Ordinary Native object 15,648 B,
internal executable 12,288 B, two objects/159 relocations. Actual target
rc42 verified all 12 typed static assertions, 49 signed/25 unsigned/
25 wide-unsigned pairs; 99 genuine production helper comparisons and
99 actual compiler integer spaceship results, no target allocation.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 0.746586388 s |
| Internal Native link | rc0 | 1.705930921 s |
| Native target | rc42 | 0.011173033 s |
| Nonzero comparison operand | rc1, nonzero_refusal.cpp:2:19 invalid operands to a comparison | 0.569736938 s |
| Runtime integer zero | rc1, runtime_zero_refusal.cpp:2:30 invalid operands to a comparison | 0.565808994 s |
| Missing floating comparison category | rc1, floating_refusal.cpp:2:24 three-way comparison requires its complete standard comparison category | 0.561604355 s |
| Broader Strict source | rc1, native_compare.hpp:14:1 CXN0001 unsupported class declaration outside checked fixed scalar-field object scope | 0.961193919 s |

Every real refusal preserved prior ordinary object and dependency
bytes. Five compiler calls, one internal link, one Native target,
4,738,338 trace bytes, no foreign execution or external IP.
Raw `/evidence/S40/receipts/native-compare-direct/` and sibling
`/evidence/S40/native-compare-direct.{log,time}`. The exact source-owned
finite strong ordering passed; installed matching positive-only gate
and actual original cxrt frontier retry remain separate. CP19/G1 only,
no full Strict self-bootstrap claim.

### Actual matching installed gate

The positive-only selected install passed first **3/3** at
**4.592639106 s**, compile 1.318279671 s, internal link
3.081674539 s and target rc42 0.009300889 s. Actual installed selected
compare/header identities under
`installed-g1-cp19-alias-compare-transaction-runtime/sysroot/usr/lib/cxc/freestanding-headers/include/{compare,cx/native_compare.hpp}`
and real production bounded_order.hpp. Actual dependency bytes
9,861, six identities, 27 probes; ELF object 15,648 B, executable
12,288 B, two objects/159 relocations. All real 12/99/99 static,
production and Native spaceship checks, zero allocation.
Three actual executions, 2,029,368 trace bytes, no foreign execution
or external IP, no repeated direct negative or source override.
Raw `/evidence/S40/receipts/native-compare-installed/` and
`/evidence/S40/native-compare-installed.{log,time}`.

Original cxrt crossed compare and reached its next genuine required
preprocessing frontier `bounded.hpp:17:2 <ranges>`, actual
2.595437695 s, outer 2.737154661 s, no object/link. This is the verified
CP19 strong-ordering prerequisite, not a complete Native Strict
self-bootstrap generation.
