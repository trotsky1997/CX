# S40 CP47 proposal — actual expected aggregate storage

**Isolated source/tests; no actual new gate yet.**

After actual CP46 original cxrt reached storage<T,E> union template,
replace its private constructor/tag selection with actual C++ aggregate
designated member initialization. New focused owned header
native_expected_storage.hpp contains only the actual two-field storage<T,E>
aggregate union, consumed directly by the real expected header.
void_storage<E> remains an actual aggregate in the latter, with unchanged
fields. The three real nonvoid and two void expected constructor
initializers name their actual alternative; retire the private selector
types and all private constructors (including explicit defaulted union
copies, which would prevent aggregate status). Real expected's public
defaulted copy/assignment remain. Implicit union copy operations must
actually retain the selected field lifetime; no runtime proof from
trivially copyable alone. No legacy tags or facade.

Actual intended ordinary fixture directly uses production mixed U64 /
DispatchError and same-type unsigned storage, void storage, both
mixed/void copy directions, public default/value/error on both mixed and
same-type, public copy/assignment state transitions, same object copy
assignment and void success/error transitions. NonDefaultError exercises
the real requirement that default success must not default-construct E.
Retains actual prior public selector semantics; private tag test paths
only are retired (CP46 exact measured source/archive/raw/doc preserved),
no active compatibility test of removed API. Lane1's exact two direct
mixed local designated shapes also occur in this ordinary workload;
no additional baseline or compile for that observation. Separate
negative ordinary source uses two union designators or wrong payload;
neither may publish an object.

Physical twelve actual compiler layout slots for mixed/same/void storage
and public results, extracted from the actual ELF object. Shared width/
alignment values compared against the prior actual CP46 measured slots,
not inferred layout. Actual Native internal link/run42, process trace,
actual no target allocation/I/O if passes. No fabricated constexpr union
execution (only actual typed noexcept/trivial constraints checked).
The independent matching Strict local mixed storage proof is lane1's
separate bounded scope: exact actual typed union declaration/local selected
alternative, exact field identities/widths/offsets and physical regions.
No claim of tagged public expected, transitions, copying ownership,
member/reference/return ABI or full self-bootstrap from ordinary results.


## Actual CP47 first ordinary compile / incomplete-observer boundary

Raw `/evidence/S40/receipts/native-expected-storage-direct`.
The actual retained matching CP46 compiler accepted the single
ordinary source compile rc0 in1.849476350 s, 640062 trace bytes,
physical object26792 B, complete accepted dependencies24807 B/
21 identities/65 probes and actual ordinary typed facts accepted.
Actual LowIR facts schema correct, requested/lowering CPU, ok=true
but complete=false across the whole reported material. There are
33 actual functions; reachingDefinitions/localInitialization
unsupported for these rows, loopPlanning empty, and actual
nativeStrictLifetime unsupported for local_mixed_shape and main.
The exact real local_mixed_shape function exists with CPU computed
complete CFG10 blocks, dominators, useDef, stackLifetime, feasibleCfg
and pointerOrigins, no fallback. The observer originally required
whole complete=true and stopped; this is not a compiler rejection,
but neither do the reported facts establish whole analysis or
Strict storage lifetime. Actual object preserved; no link, target,
negative controls or new compile executed at this point.
Any subsequent ordinary continuation must retain this precise
incomplete observation and reuse the original actual object.


The approved missing-only observer continuation retains the exact
ordinary compiler/dependency/typed/LowIR records and physical object,
then executes internal link, target and the two original negative
controls only. It requires actual relevant CPU computed local CFG,
useDef, pointer-origin/stack/dominator/feasible facts and observes
actual typed field chains for value.value, error.error.kind and
error.error.index from the existing emitted typed facts. Every actual
unsupported LowIR stage and the whole complete=false status remain
recorded. No compile replay or promotion to Strict lifetime proof.


## Completed actual CP47 ordinary source-first gate

Raw `/evidence/S40/receipts/native-expected-storage-direct-completion`.
Actual only four new actions: genuine internal link 2.057835464 s,
target42 0.030424594 s, two actual negative compiles
multiple-alternatives 0.727216121 s and wrong-payload0.810855874 s,
both rc1, no negative object. Actual1801207 trace bytes. Diagnostics:
multiple-alternatives original4:46 `a designated list of a union with
several elements`; wrong-payload5:36 `invalid implicit conversion`.
The actual prior accepted object and dependency/diagnostic/typed/LowIR
files byte-identical; positive compile not repeated. Original physical
object26792 B, internal Native link2 objects/80 relocations, image8192 B.
Target execve/exit_group only, no output or allocation. All 24 ordinary
behavior checks passed, including actual public expected default/value/
error, mixed and equal T/E, void, copies/assignment in both directions,
self-assignment and nondefault error type. No inactive read in positive.

Actual physical 96-byte GLOBAL OBJECT cxrt_expected_aggregate_layout
values extracted from actual ELF: mixed storage16/8, same storage4/4,
void storage16/8, mixed expected24/8, same expected8/4, void expected24/8
(size/alignment). All eight shared prior physical width/alignment slots
equal actual CP46 measured layout, not assumptions. Actual local
typed field-chain evidence preserved: owner value127/error128 type52;
value member130 U64 type50; error member131 class type67; nested
kind104 enum type51, callback_failed129 enum type51; nested index105
U64 type50. Relevant local CPU CFG10 blocks/useDef/dominators/stack/
feasible/pointer-origin statuses computed complete no fallback.
Whole report ok=true, complete=false; actual unsupported stage records
33 reachingDefinitions,33 localInitialization,2 nativeStrictLifetime
(local_mixed_shape and main) retained. Ordinary acceptance does not
constitute those missing proofs. The independent exact local mixed
Strict proof, public expected tag/ownership/copy and return ABI remain
separate. No other new probe or compiler replay.


## Actual CP47 matching selected installed ordinary positive

Raw `/evidence/S40/receipts/native-expected-storage-installed`.
Actual matching selected installed header/expected wrapper without
source overlay. Compile1.999179560 s, internal link1.508800869 s,
target42 0.028263251 s; three actual actions, 1278569 trace bytes.
Actual dependencies24807 B/21 identities/
133 probes; object26864 B, internal link2
objects/80 relocations, image8192 B.
Same actual physical ELF layout as direct: mixed/same/void storage
16/8,4/4,16/8 and mixed/same/void expected24/8,8/4,24/8.
The actual public/storage/runtime behavior fixture target42;
execve/exit_group only, no allocation or output. The prior two
ordinary refusals retained, not repeated. Actual whole LowIR
complete=false, unsupported stage counts
{'reachingDefinitions': 33, 'nativeStrictLifetime': 2, 'localInitialization': 33};
relevant local CPU facts and typed member chain observed, not
upgraded to any missing Strict validation. The independent local
mixed Strict proof and original causal cxrt remain held; no runtime
expected tag/ownership/return ABI or self-bootstrap claim.
