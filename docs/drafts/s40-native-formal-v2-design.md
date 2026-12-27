# S40 G1: cx strict v2 design (bounded CLI delivered; typed reuse planned)

## Why iterate

The actual focused Native v1 CLI is a proof-collection boundary, not a
second compiler. CP118 corrected joint dogfood passed eight CLI cases:
three ordinary observations yielded pending3 (one observed, two
not-applicable); one fresh Strict case verified-scoped0; actual
CXN1003 and frontend semantic failure refused1; CXN0001 pending3;
missing source invalid2 with zero actions. The positive ordinary
Program report was 152990B, ELF4592B, compiler rc0 in 0.749803143s,
and had five observed/five pending obligations, complete=false.
Seven actual compile processes, fourteen discovery processes and
29 exact execs including eight CX invocations; no target execution.
All receipts fullStrict=false/finalAdmission=false. Only the scoped
Strict positive has scopedStrictAccepted=true. Actual retained
CP118 integration evidence is native-cx-formal-integration-sdk-driver-fix-cp118.
This is a verified focused entry using the same canonical parser/core,
not a completed full CX Native build or S40 self-bootstrap.

CP119 delivered the actual focused Native v2 command (8/8 actual
compile/link, 23/23 joint dogfood, independent parser and historical
reader units3/3 each). The public primary is cx strict, no old alias.
Check/observe are fresh actual compiler gates; inspect/compare/rules
are read-only, historical only, zero CXC/discovery/target/write. The
actual ordinary CXC registry is now emitted and projected, not a
second rule registry. Measured evidence is in
s40-native-strict-v2-view-implementation.md. The two positive ready
historical obligations are provider-machine and exceptional-control-
lifetime, not actual proof of those pending predicates.

Next, avoid redoing actual typed computations without adding a pretend
solver or another certification format. Start with the exact current
bounded scope native.expected.normal-caller.v1, not future stages.
Same-live-Program reuse/invalidation and new pending predicate proofs
remain proposed, not implemented by this delivered view.

## Minimal CLI (clean public rename)

V1 cx formal is a historical checkpoint, not a public alias. Replace the
public primary with cx strict and the previous strict operation with check;
keep the real compile flags and exit semantics:

    cx strict observe provider.cpp caller.cpp --cxc PREFIX/bin/cxc --out NEW
    cx strict check source.cpp --cxc PREFIX/bin/cxc --out NEW
    cx strict inspect NEW/receipt.json [--next|--json]
    cx strict compare OLD/receipt.json NEW/receipt.json [--json]
    cx strict rules NEW/receipt.json [--json]

Only the first two run CXC; check remains the fresh Strict gate.
Inspect/compare/rules are bounded read-only projections, no compiler or
SDK discovery process, no target, no writes or implicit retry. Rules
displays the recorded CXC-owned catalog only, not a duplicated CX or
live global registry; v1 graph unavailable. A parsed
historical report is not a current accepted proof. Proposed query exit3
for a successfully displayed historical view, exit2 for malformed or
unavailable input; no exit0 scoped certification from disk. Keep the
recorded task exit separately (including historical 0). No automatic
fix or compile on --next; a later explicit request may run a fresh
actual observe/check. No separate plan/prove or bare live rules command
until a real producer-backed obligation graph needs one.

Human output names historical provenance, scope, recorded task status,
the first actionable unresolved obligation, its blocking dependencies,
actual source/IR/physical witness locations and available raw report.
For the CP118 observed report the next bounded engineering task is
same-program-provider-machine; remaining pending are
same-program-layout-elf, exceptional-control-lifetime, general-abi,
final-strict-admission. The historical v1 report supplies no actual
dependency DAG or missing-witness location; show those as unavailable
rather than inventing them. For the two not-applicable reports,
source-normal-handoff-effects was not run (scope-not-selected), not a
proved failure; do not suggest that an unmatched scope is safe or
force it into this rule. Strict refused/pending shows real diagnostic
and reason, not ordinary observation obligations that never ran.

Compare aligns scope + stable obligation IDs (not index or source text),
reports state/reason/provenance changes and explicit incomparable
schema, operation, scope, graph/rule revision, recorded compiler/SDK/
target/edition/flags and ordered source identity. Only exact output
role paths are excluded; no live identity probe. It cannot classify a change as improved
safety or establish current freshness simply by comparing disk fields.
For v1 show exactly recorded facts only; no reverse engineering
compiler predicates in CX. A separate projection schema (proposed
cx.strict.view.v2) includes view kind, source receipt paths,
historical/status-not-current, original recorded status/exit, actual
scope/obligations/differences, blockers/next when supplied, and
compilerActions=0/discoveryActions=0. Fresh task/help schemas are cx.strict.task.v2 and cx.strict.help.v2;
v1 cx.formal.task.v1 is readable only as historical evidence. Text and
JSON use the same projection. Unknown schema, duplicate/missing identities, invalid state
or impossible dependency graph fail closed; bounded input reader and
deterministic ordering reuse current Native infrastructure.

## Actual producer owns evidence and dependencies

CXC typed source/MIR/ELF predicate results remain the sole authority;
CX owns argv, Native process launch, bounded receipt reading,
presentation and request scheduling only. A versioned CXC rule has a
stable scope ID, obligation IDs, explicit typed direct prerequisites,
state (observed/refused/not-run/pending), stable machine reason code
separate from diagnostic text, and a witness/blockedBy list. Witness
references name real ordered source/TU, actual source range and typed
identity (Program SymbolId/InstId, type/slot, predecessor/result),
actual selected MIR call/signature or physical section/symbol/offset/
width/relocation. Omit unavailable witness, never manufacture one;
numeric IDs are invocation-scoped, not cross-TU or persistent identity.

Proposed graph for this actual scope (CXC must verify each edge;
the v1 serialized order alone is not evidence of edges):

* source-normal-handoff-effects -> preopt-caller-abi ->
  selected-caller-abi -> physical-caller-footprint.
* normal-scalar-control depends on actual source/preopt scalar facts
  and decoded physical control/footprint.
* same-program-provider-machine needs actual source provider closures,
  store/destructor/normal handoff, selected Program and its retained
  physical ranges and caller relocation ownership; independent of
  assuming provider bytes from a different artifact.
* same-program-layout-elf needs actual source layout/data identity,
  placed/decoded data and real roundtrip ELF in the same Program.
* exceptional-control-lifetime needs actual exceptional paths, cleanup
  and ownership; normal-path control is not this proof.
* general-abi needs actual target convention, call/return/stack and
  physical/link boundary facts, not inferred hidden-result behavior.
* final-strict-admission is the actual existing Strict gate; observing
  all other named nodes would still not turn ordinary into Strict.

The producer explicitly describes prerequisite relations for pending
nodes before CX ranks a frontier. Select a ready pending node only if
its producer-declared prerequisites are satisfied, prefer the first
stable priority among ready nodes, show independent ready siblings and
actual refused/blocked roots, not all descendants in one vague error.
Unknown edge, cycle, refused prerequisite or missing graph means
blocked/unavailable, never observed. Existing v1 reasons such as
outside-bounded-observation, scope-not-selected, prior-obligation and
ordinary-observation-only retain their meaning. Additional actual
reason codes distinguish a missing typed witness, stale prerequisite
and rule/identity mismatch; not interchangeable with a predicate refusal.

## Reuse only in the live compiler graph

Initial reuse is in one immutable CXC Program/invocation, local typed
objects and already-computed predicate results, not saved JSON. Key by
typed exact scope/obligation + actual live Program identity and
dependency revisions; no pointer/ID equivalence across invocations.
Keep dependency edges and actual prerequisite revisions, not one global
success bit. Invalidate downstream as follows:

| Actual changed input/producer | Rebuild/invalidate |
| --- | --- |
| Ordered source bytes/TU, include/module resolution, source identity | affected typed/source graph and dependents |
| Compiler/rule revision, SDK, edition, flags, target | affected typed/selection dependencies, conservatively all if unknown |
| LowIR mutation/typed layout/provider identity | affected CFG/SSA/origin, provider/layout seals and dependents |
| MIR selection, actual ABI/call convention | applicable machine facts and physical/ABI dependents |
| Placed object section/range/relocation/bytes | physical footprint/data/ELF and dependents |

Use actual immutable source buffers and producer revision tokens;
same-size/same-time edits are changes if actual input bytes differ.
Do not add hash verification or use mtime/path/extent alone as proof.
If revision or exact transitive inputs cannot be established, discard
the dependent result and compute from the real current inputs; never
trust unknown/stale/mutated disk receipts. After live graph destruction
receipts are historical navigation/reproduction hints only, even
well-formed matching JSON. Raw report/receipt consistency checks catch
inconsistent fields, not authenticity; matching two mutated files
still cannot grant admission. No persistent cross-process proof reuse
or automatic extension from ordinary facts to Strict. Recompute fresh
Strict according to its own actual rules; reuse its genuinely current
typed prerequisites only after the compiler itself proves identity.

## Smallest implementation sequence in G1

1. Delivered CP118: v1 source, SDK/process/compiler receipts,
   genuine dogfood and tests archived. Historical only after rename.
2. Delivered CP119: read-only inspect/compare/rules using actual bounded
   JSON reader, historical labels and zero invocations, with real v1
   and fresh v2 dogfood, mismatch and malformed controls.
3. Delivered CP119 producer-owned exact registry and direct dependency
   metadata; actual v2 UI uses this graph, unavailable on v1. Further
   actionable typed witness references and same-Program provider-machine
   predicate proof remain pending, with real positive/refusal controls.
4. Planned: bounded same-live-Program typed reuse for an actual repeated
   demanded predicate; invalidate actual dependencies, prove unchanged
   computations skipped and changed ones rerun. Not a general solver,
   persistent proof cache, or broader Strict admission.

Evidence for each code gate: source and unit controls, instrumentation,
doc draft, actual matching Native execution. Record real wall time,
compiler/discovery/target process counts, source/TU reads and bytes,
nodes evaluated/reused/invalidated (by reason), and repeated traversal
cost; measure cold and precise affected repeated requests on the same
actual inputs rather than arbitrary checkpoint-to-checkpoint speed.
Inspect/compare require zero child/compiler/discovery/target actions.
Tests: malformed/truncated/mutated historical receipts never admit;
same-time same-size source edit invalidates relevant source and
downstream; changed provider/layout/ABI/rule revision invalidates its
actual dependent subtree; exact live unchanged prerequisite reuses
only its true typed result; unknown identity/no matching graph fails
closed; final Strict remains freshly proved or refused. No raw JSON
check, ordinary rc0, or artifact existence can substitute.
