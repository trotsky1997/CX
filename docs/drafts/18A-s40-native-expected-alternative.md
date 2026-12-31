# S40 CP45 proposal — exact selected expected alternative predicate

**Isolated source/test design; no new actual compile, no accepted scope.**

CP44 matching original cxrt reached selected native_expected.hpp:16:1,
the actual alternative<T> declaration. The proposed source-only split moves
that exact definition into native_expected_alternative.hpp; native_expected
includes it, retaining one actual constraint implementation. No changes to
tagged union storage, constructor bodies, type identity, or runtime API.

The actual production U64 and DispatchError identity fixture
consumes only valid as an integer array extent; it never builds a
trait or expected object, accesses a payload, takes a reference, or
calls declval at runtime. A true constant must follow five actual selected,
typed dependent assertions for each concrete specialization: no cv/ref,
actual sizeof/alignof <=64/16, actual typed trivial-copy intrinsic,
actual unevaluated noexcept copy construction and assignment. The Boolean
conversion/fold and selected primitive or special-member identities must be
observed on the actual analyzer's concrete specialization; no inferred
static_assert pass from condition_checked, no observer-forced instantiation.
The sole static bool valid may be consumed as a type-only constant only
with actual canonical member identity and proof of the successful constraints,
not merely because its written initializer is true.

Negative source fixtures deliberately instantiate invalid actual cv/ref,
oversized and nontrivially copyable alternatives (ordinary compiler must
reject true instantiated assertions), plus valid specialization runtime
object and address use (Strict must reject). Exact future diagnostic checks
will be grounded in real raw receipts. First ordinary source-owned header compile/link/run on the actual CP44
matching compiler records physical ELF and all actual defined/undefined
symbols, without assuming ordinary emits no trait material. Later exact
Strict matching positive must prove physical main-only and no variable
storage, trait/declval runtime calls, exact source dependency paths and
process trace; installed positive reconnects the physical selected header. Planned 2 aliases / 2 valid-value sinks / 4 array
cells; these counts are fixture expectations, not measured evidence.
Planned new Strict summary contract: expectedAlternativePatternChecks=1,
expectedAlternativeConcreteChecks=2, expectedAlternativeAssertChecks=10,
expectedAlternativeValueChecks=2. These are expectations agreed with the
compiler owner, not measured counters. Strict run waits the actual new
proof candidate and coordination.

Existing CP44 observed declval scope and CP42 trivial-copy trait scope are
prerequisites only. Existing Strict local union proof neither admits this
mixed record alternative nor associates a union region with a runtime tag;
existing Strict ABI rejects aggregate indirect result, even though ordinary
lowering supports it. No actual expected object/ownership/ABI or full
cxrt/native self-bootstrap claimed.


## Actual CP45 ordinary source-owned gate (matching CP44 compiler)

Raw `/evidence/S40/receipts/native-expected-alternative-ordinary`.
Actual seven actions accepted by observer: ordinary compile 2.208335020 s,
internal link 1.463924440 s, target42 0.012952930 s, then four actual
semantic assertion refusals: const 1.281656805 s and reference
1.468485336 s, both header13:5; oversized 0.928116917 s header15:5;
nontrivial 0.957991162 s header17:5. Each produced rc1
`static assertion failed`, no negative object. Physical dependencies:
15424 input bytes, 18 identities, 55 probes; object1904 B, actual
native internal link2 objects/10 relocations, image8192 B. The
target only executed execve and exit_group, with no output or
allocation syscall. Actual process observations total 3574907 trace bytes.

Critically the actual ordinary object **does emit** two local read-only
`@__constexpr_template__1/2`, two weak `integral_constant<bool,
false/true>::value`, and two weak `alternative<DispatchError/unsigned
long>::valid` symbols, plus T main; no undefined symbols. Retain
this genuine physical result. Do not equate a constant's pure value
use with zero ordinary material. Any future Strict proof must account
for actual material and prove exact demand, preserving actual required
ODR/address storage; no unconditional class/trait pruning. Actual
ordinary type-constraint observation only, no Strict runtime ownership,
active alternative, ABI or self-bootstrap claim. No repeated gate.


## Actual CP45 matching Strict observer frontier — refused

Raw `/evidence/S40/receipts/native-expected-alternative-strict-observer`.
Actual one Native Strict compile, selected installed header and compiler
`installed-g1-cp45-expected-alternative-observer-runtime`,
1.879737119 s rc1, 588320 physical trace bytes. Both real findings
CXN0001 at selected native_expected_alternative.hpp:13:5, unsupported
true: `expected alternative type-only constraint retains actual static
storage demand`. Actual observer counters: pattern1, concrete2,
assert10, value2; assertDemands2, valueDemands4. sourceFunctionsChecked1,
functions0, arrayPhysicalRegions0, objectBytes0, LowIR/Machine/Object/ABI
validation all false. No original new object, internal link, target or
remaining negative-control execution. Actual constraints were observed,
but the storage-demand boundary correctly refused. The retained prior
ordinary real symbols and separate future true ODR controls determine
the next exact correction; no demand elimination, no accepted Strict
alternative, no runtime expected lifetime or ABI claim. No rerun.


## Actual CP45 corrected matching Strict positive

Raw `/evidence/S40/receipts/native-expected-alternative-strict-demand`.
Actual compile 2.440374396 s, internal link 1.453114859 s,
target42 0.015073874 s, 1210455 trace bytes. Matching actual
source-derived two-class constraint proof counters pattern1/concrete2/
assert10/value2; assert consumed4/value consumed2, actual remaining
demands zero/zero. Four actual physical array cells and two checked
reads; LowIR, machine, object, ABI all validated. Actual machine18
instructions/69 code bytes, object2168 B, only T main and no undefined
symbols. Selected installed dependencies15424 B/18 identities/118
probes, no source overlay. Native internal link2 objects/6 relocations,
image4096 B; target exec/exit only. This is the actual pure type-only
constraint acceptance for two production alternatives, not expected
runtime ownership or returned aggregate ABI. Existing separately
admitted ordinary gate remains retained. The matching missing Strict
negatives and corrected ordinary material/true ODR controls are
distinct outstanding actual gates; do not repeat this positive.


## Completed actual correction controls (no positive Strict repetition)

Missing-only Strict controls raw
`/evidence/S40/receipts/native-expected-alternative-strict-missing`.
Only two actual compiles, rc1 each, runtime-object1.609436587 s
and address-use1.799476479 s; 1176790 trace bytes. Original accepted
Strict object/receipt/image retained byte-identical, not compiled,
linked or executed again. Runtime-object actual unsupported CXN0001
at original4:1 alias,5:12 object lifetime and0:0 runtime member
demand from type-only template. Address-use unsupported CXN0001
at original4:1 alias and5:12 local declaration; definite CX1003
5:52 raw pointer access requires unsafe(pointer_deref), unsupported
false. Neither negative publishes an object.

Corrected **ordinary installed positive only**, raw
`/evidence/S40/receipts/native-expected-alternative-ordinary-demand`.
Actual compile1.341978455 s, link1.410419633 s, target42
0.013007686 s; 1214829 trace bytes. Physical object1016 B
(previous actual ordinary1904 B), two retained local read-only
8-byte array images @__constexpr_template__1/2, T main, no
four undemanded weak members and no undefined symbols. Actual
15424 dependency bytes/18 identities/118 probes, link2 objects/
10 relocations,8192 B image; actual target exec/exit only.
Earlier actual four ordinary semantic refusals untouched.
Separate true ODR preservation actual passes in
18A-s40-native-expected-alternative-odr.md. This proves only the
exact observed expected alternative constraints/value-only demand
and preserves actual ordinary addressed members, not the tagged
union runtime, ownership, aggregate return ABI or full self-bootstrap.
