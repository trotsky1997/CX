# S40 — real selected typed concepts prerequisite

The original cxrt crossed selected string_view and genuinely refused at
`support/cx/safety.hpp:3:2 <concepts>`. Its exact integer concept excludes
bool and non-signed/unsigned character-code types from std::integral;
bounded.hpp additionally uses same_as, safety.hpp's span wrapper and
ErrorContext use constructible_from. The unchanged production integer
concept is shared through `support/cx/core/integer_concept.hpp`, used by
the actual safety.hpp and independent fixture. No alternate arithmetic
or fake concept test body stands in for it.

The finite selected source `<concepts>` wrapper and
`cx/native_concepts.hpp` implement exactly same_as using the real
symmetric typed identity trait, integral using the actual frontend's
typed integral query, destructible using its typed nothrow-destruction
query and constructible_from using actual destruction plus variadic
typed construction viability. The compiler's genuine semantic
analysis—not a hand-authored always-true constant—decides access,
deleted/default/explicit/multiargument constructors and destructor
exception specification. No general concept suite, ranges or borrowed
lifetime/concurrency proof is claimed.

The independent witness checks 45 typed static constraints across cv,
references, pointers, enum and scalar distinctions, genuine production
cx::integer, constructors with zero/one/multiple arguments including
deleted/private ctor, deleted/throwing destructor, real CX Error and
actual selected span array lvalue/const/rvalue admission. Its actual
constrained function dispatch verifies complementary and subsuming
constraints in 16 rounds/96 selected calls, and constructs two
actual typed objects. Native target42 only after all predicates; no
allocation. Two controlled unsatisfied constraints refuse publication,
and the actual broader Strict template/ownership source remains
unsupported without changing the existing proof admission. Each
refusal preserves the accepted ordinary object and dependencies.
Direct source selected gate first and later explicit installed
positive-only gate, no duplicate negative. S40 G1 only.

## Actual source-owned first gate (CP18)

Current actual CXC passed **6/6** first. Physical accepted ordinary
dependency receipt: 51,066 bytes, 26 identities, 98 probes including
the exact source-owned concepts wrapper/header, genuine
production integer_concept.hpp and result.hpp. Actual CXC object
4,456 B, internal executable 8,192 B, two objects/20 relocations.
Target exit42 verified all 45 genuine typed static constraints,
16 selection rounds, 96 chosen calls and two real constructed
objects, without allocation syscalls.

| Actual action | Result | Per-action elapsed |
|---|---|---:|
| Ordinary compile | rc0 | 2.431958857 s |
| Internal Native link | rc0 | 2.223789156 s |
| Native target | rc42 | 0.009181207 s |
| Unsatisfied production integer constraint | rc1, integer_refusal.cpp:3:19 no viable function for the call | 0.728746345 s |
| Deleted construction constraint | rc1, constructor_refusal.cpp:5:19 no viable function for the call | 0.654625215 s |
| Unsupported broader Strict | rc1, first type_traits_core.hpp:8:19 CXN0001 template parameter outside native basic type substitution, 64 errors | 2.961565331 s |

The original gate did not record a separate outer elapsed, so none is
invented. All three refusals preserved the previous accepted ordinary
object/dependency bytes; no failed target run. Four compiler requests,
one internal link and one real target, exactly 4,338,852 trace bytes,
no external IP or foreign execution. Raw
`/evidence/S40/receipts/native-concepts-direct/` retains the individual
process traces and events, dependencies, link proof and Strict refusal.
Only source-owned finite concepts scope verified; actual selected
installation and next original cxrt retry remain distinct.
CP18 current G1 only, not included in previous CP17, no full
self-bootstrap claim.

### Actual matching selected install

The installed positive-only scope passed first **3/3** at
**6.649146395 s**, actual compile 2.133306394 s,
internal link 4.257180496 s and target rc42 0.010365374 s.
Actual selected identities
`installed-g1-cp18-unordered-optional-concepts-runtime/sysroot/usr/lib/cxc/freestanding-headers/include/{concepts,cx/native_concepts.hpp}`,
genuine production integer_concept.hpp and result.hpp,
51,066 input bytes, 26 identities, 151 probes. Actual ELF object
4,456 B, executable 8,192 B, two objects/20 relocations,
all 45 typed static checks/16 rounds/96 calls/two objects and zero
actual target allocation verified. Three real invocations,
2,106,016 trace bytes, no foreign executable/external IP, no direct
negative repeated and no CXC source wrapper overlay.
Raw `/evidence/S40/receipts/native-concepts-installed/` and
`/evidence/S40/native-concepts-installed.{log,time}`.

The original cxrt subsequently crossed concepts and reached the genuine
next blocker `support/cx/core/bounded.hpp:11:2 <compare>`
(actual compile 1.781351564 s). This closes only the finite selected
concepts prerequisite; still no full Native Strict self-bootstrap generation.
