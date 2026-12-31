# S40 CP20 — actual cxrt narrow checked integer operation dependencies

The original cxrt crossed compare and refused at the unrelated
`support/cx/core/bounded.hpp:17:2 <ranges>` include. Its actual
three try_cast calls and one try_mul call use neither Bounded class
nor generic indexing/slicing/ranges. The two existing public
operations now reside in `support/cx/core/checked_integer_ops.hpp`;
the original bounded.hpp includes that same header and retains all
other prior definitions. The actual original runtime includes only
the narrower header. No fake selected std::ranges or host library
fallback, no future generic ranges implementation claim.

The existing try_cast signature, success and exact out_of_range
Error identity remain. Its original std::in_range dependency is
replaced by the checked project-owned integer_in_range implementation:
use the actual selected numeric_limits sign and digit counts for
the supported integer types. Same-sign widening is always
representable; narrowing compares both bounds in the actual
wider source. Signed-to-unsigned rejects negative values before
comparing a representable upper bound. Unsigned-to-signed accepts
only proven digit coverage or an exact upper-bound check. Never
cast an out-of-range value to the destination. The existing
try_mul zero guard and signed quadrant/unsigned residual division
guards are unchanged except the actual numeric_limits sign query
replaces the otherwise unneeded is_unsigned trait. The product
returns the genuine existing Result<T> and Error operation codes.

Direct real Native fixture uses the same functions as production:
28 casts and 28 products across signed/unsigned 8/16/32/64-bit
bounds, 32 success and 24 actual refused result values, including
cxrt's native page count × size and U64 overflow, signed minimum
times -1, exact maxima and mixed-sign range corner cases. Actual
selected dependencies must include the narrow actual shared
ops and real Result but no ranges, compare, bounded or safety
header. Actual linked target rc42 with no allocation only after
all exact value/Error identity checks. Controlled bool target and
mixed operand type constraints and broader unsupported Strict source
must refuse publication while preserving prior ordinary object and
dependency bytes. Same existing CP19 selected SDK, no new
producer/installer component or duplicate historical gate. After
direct actual success, single exact original cxrt retry is still
a separate required-source proof frontier. CP20/G1 only.

## Actual current first narrow gate

The direct source-only CX change using the existing selected CP19
compiler passed **6/6**, **10.652448804 s** outer. Actual accepted
dependency report: 58,665 bytes, 30 identities, 163 probes, genuine
shared checked_integer_ops.hpp, integer_concept.hpp and result.hpp,
zero unrelated ranges/compare/bounded/safety inputs. Actual object
63,144 B, target ELF 20,480 B, two objects and 420 relocations.
Native executable rc42: 56 actual boundary checks (28 casts and
28 products, 32 accepted, 24 exact error identities) and zero
allocation system calls.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 1.586324373 s |
| Internal Native link | rc0 | 3.518572689 s |
| Native target | rc42 | 0.011363391 s |
| Noninteger bool | rc1, bool_refusal.cpp:2:24 no viable function for the call | 1.454064953 s |
| Mismatched multiply operands | rc1, mixed_refusal.cpp:2:24 no viable function for the call | 1.222089541 s |
| Broader Strict source | rc1, type_traits_core.hpp:9:19 CXN0001 unsupported template parameter outside native basic type substitution | 2.505089109 s |

All three actual refusals preserved prior ordinary object and
dependency bytes. Four real compiler calls, one internal link and one
actual Native target, 5,277,421 traced bytes, no foreign executable or
external IP. Raw `/evidence/S40/receipts/checked-integer-ops-direct/`
and sibling `/evidence/S40/checked-integer-ops-direct.{log,time}`.

Actual single original changed cxrt probe subsequently crossed the
unnecessary ranges dependency, with the exact current already installed
CP19 compiler: actual rc1 after 1.488111221 s (outer 1.595170362 s),
next genuine missing `src/runtime/cxrt.cpp:5:2 <atomic>`. No object,
link, or target was produced. Raw
`/evidence/S40/receipts/cxrt-selected-checked-integer-frontier/`.
The narrow actual dependency closure was advanced without an
independent producer rebuild, but full Native Strict G1 remains
blocked; zero successful self-bootstrap generations.
