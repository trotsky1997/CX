# S40 G1 CP86: actual implicit union move evidence, no SDK API change

CP85 actual previously blocked genuine vendor descriptor fixture crossed
json.hpp21184 enum swap to line21185 union swap, semantic rc1
4.636939196s, one complete diagnostic zero omitted, no object or target.
Raw native-descriptor-text-enum-swap-cp85. Actual json_value private union
20346..20582 has four pointer alternatives and bool, signed/unsigned
64-bit and floating alternatives. It defines converting/default
constructors and ordinary destroy(value_t), not copy/move operations or
destructor. External m_data.m_type determines active alternative. The
first actual m_value swap has mutable same union lvalues. No established
Native active-member move lowering proof for this type.

Language basis: https://eel.is/c++draft/class.copy.ctor and
https://eel.is/c++draft/class.copy.assign specify implicit union copy/move
operations using object representation and establishing corresponding
destination nested lifetimes. https://eel.is/c++draft/utility.swap
specifies exchange with genuine move constructible/assignable constraints.
Do not write a byte-copy helper, inspect inactive alternatives, infer
ownership from pointer bits, relax Strict or presume all unions.

Exact CP86 proof-only CX fixture: independent union with four distinct
non-owning pointer types and four scalar alternatives, real explicit
constructors and implicitly defined move constructor/assignment, no
custom copying, no product header/source edits. Actual eight type/layout/
trivial/noexcept assertions. External tag references updated explicitly
after each genuine cross-alternative assignment. Each pair verifies active
members only after constructor, assignment and self assignment while its
tag is current. Eight exercise calls cover all eight alternative types in
both directions,16 implicit move constructions,16 cross assignments,
16 self assignments, four live independent automatic owners; pointer
identity and dereference checked after both exchange directions, full
signed/unsigned high values and double/bool. No manual bytes, inactive
reads, fake vendor/mock or allocation. Language-level operation witness,
not JSON object ownership/payload destruction or general union/ABI proof.

Planned actual gate not run: immutable matching CP85 selected runtime,
no source overlay. Real compile typed/dependency and compile-facts
LowIR receipts, actual telemetry/MIR/ELF/relocation/disassembly and
internal cxclinker/target42, physical zero target maps/releases and no
external I/O. Ordinary facts may be incomplete; report actual statuses
without waiving proof. Actual deleted-assignment control and Strict
refusal of same source only after ordinary positive. Stop first genuine
refusal, preserve raw, no automatic adjustment or rerun. Actual SDK
union swap only considered after this evidence; no vendor reprobe,
original-main run or full Native Strict generation claim.

## CP86 actual proof-only direct gate (no product API)

Actual 5/5 PASS on immutable CP85 selected runtime; raw
/evidence/S40/receipts/native-union-move-direct. Outer6.524s, compile
2.173856178s, internal link1.539756257s, target42 .027508163s. 21 input
identities30223B/106 probes, object11432B/image8192B, 2 objects/39
validated input relocations. Actual telemetry12 functions,523 LowIR/
429 MIR instructions,1589 code bytes,110 compile relocation records.
Eight layout/trivial/noexcept assertions accepted. Target verified all
eight active alternatives in both directions,16 implicit move
constructions/16 cross assignments/16 self assignments; all four live
owner identities/pointer dereferences and scalar values preserved.
Physical target only execve/exit_group; zero allocation/mapping/release,
total five action trace2626150B. Actual deleted assignment refused
" use of a deleted function" at9:5 rc1 .970605211s, no object.
Same positive source actual Strict refused CXN0001 unsupported rc1
1.315545587s, no object/target; not a Strict admission.

LowIR actual global ok:true complete:false. exercise symbol1 actual CPU
CFG/useDef/pointerOrigins/stackLifetime computed complete, actual
reachingDefinitions/localInitialization/nativeStrictLifetime unsupported,
not proof of all lifetimes. Physical disassembly actual exercise
loads/stores 8-byte GPR pairs at 0x113/116 and 0x122/125 (two
implicit construction stores to frame slots -8/-16),0x16b/16e and
0x182/185 (two cross assignment stores to reference destinations),
0x1c6/1c9 and 0x1d4/1d7 (self same-address assignment).
These are compiler lowering of real implicit language operations, not
source-level representation access or a generic copy waiver.
Typed/dependency/LowIR and physical ELF/disassembly receipts retained.
This exact independent witness does not prove real JSON object ownership,
union tag coupling of arbitrary callers, general ABI or full Strict
lifetimes. No SDK swap API added, no vendor fixture/main reprobe.
Actual exercise LowIR six memoryCopies/copyLifetimeEffects/
memoryTransferOverlap rows at instructions7,11,34,42,65,69, each known
8-byte extent. Rows7/11 initialize frame slots4/5 completely, later
reference destinations lack concrete caller slots; all overlap relation
0/policy1 observed, not a proof of disjointness or alias classification.
No stackEpochAccesses rows; no wider lifetime conclusion.
