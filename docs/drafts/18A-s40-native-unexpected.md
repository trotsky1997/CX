# S40 CP50 proposal — actual unexpected error owner

**Isolated source/test design; not yet applied or measured.**

CP49 actual original cxrt first refusal native_expected_primary.hpp:16:1
is the real unexpected<E> class. Actual cxrt.cpp and
dispatch_execution.hpp produce std::unexpected(DispatchError{...}) using
the actual deduction guide; the primary expected constructor takes a
const unexpected<E>& and accesses error.error(). This genuine owner
cannot be removed or replaced by a type-only bypass.

Move the exact unchanged unexpected class and deduction guide into the
explicit owned native_unexpected.hpp with its actual alternative
constraint dependency. Primary expected includes it; public API, member
privacy, constructors/accessors and full public umbrella are unchanged.
One genuine new selected header only after actual direct gate. Separate
ordinary fixture includes only that actual header and actual DispatchError.
It exercises the exact local fully initialized named record + CTAD +
const owner + immediate nested reads shape, then prvalue and independent
source mutation controls with full U64 error indices. No reference escapes
or byte observations, no generic copy/return-class claim. Actual
compile-time type identity, selected const/mutable accessor reference
types and typed noexcept queries; mutable accessor is not executed.
No-default and wrong-payload real negative controls. The ordinary actual
target must return42, with actual native internal link and no target I/O
or allocation. Actual size/alignment values for class and record measured
from physical compiler-emitted ELF data, actual ctor/getter symbols,
machine bytes and named call relocations, typed/LowIR facts from same
compile. MIR/encoding telemetry only if emitted by the actual same
compiler invocation; never reconstruct or pretend machine metrics.
Whole LowIR incompleteness, if actual, must remain explicit.

Prior actual ordinary storage machine evidence from CP47 showed the
unexpected<DispatchError> constructor moving 16 bytes with MOVUPS and
const error getter returning rdi->rax. This includes padding and is
not evidence that padding is initialized or safe to inspect. Preserve
that actual historical evidence and observe the current real machine
again. Independent future Strict proof must establish exact typed
constructor destination/argument ownership, initialized fields, physical
copy semantics with inaccessible padding or scoped fieldwise lowering,
const accessor subobject identity and immediate nonescaping reads.
No generalized memcpy, reference escape, arbitrary class, returned
aggregate ABI, public expected active lifetime or full self-bootstrap
proof from this ordinary fixture.


## Actual CP50 direct ordinary gate — passed

Raw `/evidence/S40/receipts/native-unexpected-direct`, retained final
CP49 shift-runtime compiler with actual source-owned header.
First five actual actions: compile1.870557204 s, internal link
1.465248687 s, target42 0.037827398 s, no-default rc1
1.055587927 s, wrong-payload rc1 1.122095351 s; actual2469343
trace bytes. Accepted complete dependency closure17717 B/
19 identities/57 probes, object5280 B, Native internal link
2 objects/21 relocations, image8192 B. Target actual execve/
exit_group only, no allocation or output. Actual fresh named
const owner, prvalue CTAD and independent source-mutation/full
U64 immediate field reads passed. Actual compile-time identity
and const/mutable accessor types/noexcept checked. Negative
source4:49 no default constructor for the class, wrong-payload
4:49 no viable function for the call; no negative objects.

Physical actual 32-byte GLOBAL OBJECT cxrt_unexpected_layout:
Owner size16/align8, DispatchError size16/align8. Actual local
typed constructor entity75 at24:23; input81 type34 actual
reference conversion form1 target39/result40; const result82
type43, actual getter77 direct selected call twice at25:8
and26:8, corresponding object conversion form1 target42/result43,
nested kind68 and index69, enum callback_failed76.
Actual LowIR local function2 CFG7 blocks, constructor3 and
getter4 each1 block; relevant CPU CFG/useDef/pointerOrigins all
computed completed no fallback. Whole LowIR ok=true but
complete=false: reachingDefinitions5, localInitialization5,
nativeStrictLifetime2 unsupported. This genuine partial result
does not establish Strict local initialization/ownership.

Actual same compile telemetry emitted: functions5, LowIR150,
MIR114, code401 bytes, encodePasses7, encodeMirVisits194.
Actual ctor symbol12 bytes, 7 named physical relocations;
unchanged MOVUPS 16-byte transfer (%rsi) to xmm7 to (%rdi).
Actual const getter symbol9 bytes,14 named physical relocations;
mov rdi to rax. This is a legitimate ordinary observed bulk
representation copy, not a finding that all padding bytes are
initialized or a Strict copy permission. Actual named and local
field/selection records retained for separate exact Strict proof.
No generic byte copy, mutable accessor/escape, aggregate return
ABI, public expected lifetime or full self-bootstrap claim.


## Actual CP50 matching selected installed ordinary positive

Raw `/evidence/S40/receipts/native-unexpected-installed`.
Actual matching selected installed owned header, no source overlay.
Compile1.836112247 s, internal link1.557338125 s, target42
0.030892117 s, three actual actions, 1264374 trace bytes.
Actual dependencies17717 B/19 identities/
123 probes, object5344 B, internal Native
link2 objects/21 relocations, image8192 B.
Actual physical layout owner16/8 and record16/8 equals prior direct.
Actual typedef/selected constructor/ref getter/typed nested member
identity and relevant CPU cfg/useDef/pointerOrigins observed in the
installed scope. Physical actual ctor and const getter remain
12 and9 bytes, respectively, with7/14 named relocation edges;
actual MOVUPS16 and rdi->rax remain ordinary physical observations,
not padding permission. Same compile actual telemetry 5 functions, LowIR150, MIR114, code401 B, encodePasses7, encodeMirVisits194.
Whole LowIR complete=false,
actual unsupported stage counts {'reachingDefinitions': 5, 'nativeStrictLifetime': 2, 'localInitialization': 5}.
Target execve/exit_group only; actual two prior negative controls
retained, not repeated. No accepted Strict constructor/field copy,
padding, accessor lifetime or aggregate ABI. Independent actual
scoped local Strict proof remains held, as does original causal cxrt.
