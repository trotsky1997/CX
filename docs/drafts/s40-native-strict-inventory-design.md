# S40 G1: cx strict inventory design (proposal, no implementation)

## What can be counted today

Two independent recorded source-action inventories, NOT a global proof
denominator or current complete product graph:

* CXC actual current configured maintenance graph:
  work/cp17-local-gcc16-maintenance/obj/dev/.d and corresponding .o,
  configured dev/frontend_source_sets.mk and Makefile cxc target.
  714 configured engine IDs + 2 entry actions = 716 distinct actual
  source/object/.d identities; zero missing/extra within that
  configured closure. Canonical cxc-source/dev/frontend_source_sets.mk
  currently declares 716 engine IDs + 2 entry = 718; two real
  unconfigured source roles preprocess/source/source_input and
  preprocess/source/tu_dependency_facts_json. They must be reported
  separately as declared/not-configured, not silently treated as
  compiled. Subtool source sets pptoken21->23, posttoken32->34,
  ppexpr29->31, preproc44->46, cppgm714->716 overlap; do not sum.
* CX historical actual configured main target closure from
  /opt/cx-m2-dev/stages/s29-cps-install/build/build.ninja
  (1,146,943B, earlier CP23 configured maintenance graph): 887
  compiler actions = 886 distinct project source TUs + one generated
  PCH; 23 target categories (including cx483 with PCH, tensors96,
  HTTP47, model schema43, API42, analyzer36). No test/example/
  third-party source paths in that closure. This is not the current
  regenerated full CX graph. Current actual focused Native strict CLI
  seven compile TUs constitute a separately labeled graph; do not
  add them to the historical closure or assume full current CX.
* Thus 1,602 identified project source TUs across those two distinct
  recorded scopes, plus the historical generated PCH. This is neither
  the total current product source count nor the count of proof
  obligations. Current full Native Bootstrap and Strict are unproved.

Existing source-owned inventory roles: CX
tests/s40_native_cx_bootstrap_attempt.py root_inventory/plan_inventory/
source_rows and its source identity unit distinguish incomplete
authored-root-manifest-only from canonical cx-plan/1 selected package
plan. src/native_strict_module_graph.hpp strict_module_inventory and
actual selected module graph preflight bind real providers/imports
when available; graph validity is not body safety.
src/build.cpp Builder emits actual compile_commands.json after build
(artifact_root(plan.root)/compile_commands.json). These are distinct
authority levels: declared selection, configured build actions,
actual executed compile actions, actual typed proof instances.
An old Ninja graph, configured Makefile/.d count or compile command
database alone is not a complete current plan or a proof count.
No raw source grep, file-extension count, or guessed old source set.

## Public query

    cx strict inventory MANIFEST [--receipt RECEIPT ...] [--json]

One explicit existing source-owned resolved action manifest first.
Read-only by default: no compiler, discovery, scanner, link, target,
source or embedded artifact reads; no shell, writes or implicit
configure/build. Receipts optional and bounded; display them as
recorded historical evidence only. Proposed view schema
cx.strict.inventory.v1: scoped denominator provenance, completeness,
counts and exact missing/unclassified rows, recorded proof coverage
states, fullStrict=false/finalAdmission=false/currentProof=false,
compilerActions=discoveryActions=targetActions=0. Query exit3 for
readable historical/partial inventory, 2 malformed/unavailable, not
0 proof admission. Text and JSON same projection. No artifact
generation unless explicitly requested by the user separately.

Manifest source must be actual CX build planner/exported resolved
action graph or an explicitly identified observed configured CXC
source-action capture; do not execute argv from arbitrary JSON or
pretend parsing a Make/Ninja command is a typed build plan. Initial
implementation should expose existing actual resolved cx-plan/1
source/action roles and recorded compile graph provenance, not add
another build solver. Legacy observed lane6 graphs can be represented
as historical configured inventories with their actual action rows
and limitations, not converted into fabricated current build
manifest. A genuine current whole-target manifest requires actual
CX plan and configured source-set reconciliation, not inventory
itself running a build.

## Denominators and exact row identity

A proposed producer-owned bounded manifest contract identifies
project/repository, resolved target and package/source-set, selected
frontend/backend/ABI/edition/SDK/safety/options, stage/checkpoint,
capture kind and completeness reason; actual original authority
path(s) and observed/configured distinction. Each build action row:

* stable action identity within that actual plan, source path,
  object/output identity, target/category and classification as
  project/third-party/generated/PCH/test/other/unknown;
* ordered selected source(s) and actual module interface/partition/
  implementation/provider/import relationships only where actually
  reported, not inferred from extension or text; generated identity
  distinct from source;
* actual selected compilation context (bounded typed settings and
  normalized recorded flags/includes/module dependencies, no shell
  execution or arbitrary argv passthrough), configured/declared/
  executed status and reason for absent/unconfigured action.

Count compilation actions and distinct project TUs separately;
same source under different package/target/flags is not the same
action. A shared engine TU appearing in several subtools is not a
new unique source; report per target closure and explicit overlap.
Missing manifest, missing/unconfigured row, new target, unknown
category or incomplete source/module graph remains visible and
prevents a full denominator claim. Do not add focused/current and
historical whole-target counts or declare a nonexistent target
covered. Record denominator scope and capture time/checkpoint, not
one cross-repository completion percentage.

Example human counts today (recorded, not a generated new inventory):

    CXC configured: 716 source actions; canonical declared: 718;
    2 not configured; typed project-wide proof denominator unknown.
    CX historical main: 887 compile actions (886 project TUs + PCH);
    current full configured denominator unknown; focused 7 separate.

## Proof coverage is a second, typed denominator

Rule catalog count (currently ten for one bounded ordinary CXC
native.expected.normal-caller.v1 scope) is not an instance count.
A production TU may have zero, one or many applicable proof demands
depending on actual typed Program, mode, source/semantic identity,
CFG/SSA/lifetime/ABI and selected rules. Never multiply catalog
size by source count or convert ordinary compile success into Strict.

Only actual CXC typed proof-demand enumeration can supply a
denominator of applicable obligation instances, with explicit
whether enumeration complete. A future producer event binds ordered
source/TU and build action context, real Program/source typed entity
identity and scope, actual rule/registry revision, obligation
instance identity, applicability, state/reason and actual predicate
witness reference (Source/LowIR/MIR/physical as relevant).
Identifiers scoped to their actual live Program/invocation; no
persistent ID equivalence across unrelated source or compiler
contexts. Current formalProof observations provide only their own
bounded scope/ten ordered recorded states, not all production
entity or TU proof demands. Current scoped Strict check reports its
accepted/refused/pending current action, not unrelated providers or
all obligations. Missing complete enumeration -> obligation
denominator unknown. CXC owns typed predicate and demand authority;
CX only joins recorded actions/events and displays gaps.

Coverage categories are recorded per exact action/scope/instance,
not guessed overall safety:

* uncovered: actual selected manifest action has no associated
  recorded coverage; this is action coverage, not count of missing
  proof instances;
* unknown: absent authoritative graph/demand denominator, ambiguous
  mapping, unclassified context, incompatible source/target/SDK/
  edition/flags/rule revision, stale/partial evidence;
* pending/not-run/not-applicable: actual declared CXC result and
  reason, not-applicable not treated as proof or refusal;
* refused: actual matching CXC result/diagnostic, no blanket failure
  for other actions or scopes;
* observed: actual bounded ordinary typed observation, never final
  Strict; verified-scoped historical: actual recorded scoped Strict
  success, not current admission or whole Program coverage.

No inferred missing obligations or all-project percent from partial
receipt aggregation. Report counts by explicit denominator (e.g.
recorded action coverage and per-scope known typed instances) and
separate unknown/uncovered. Different proof instances cannot be
deduplicated across incomparable Programs or remapped to a new
source context based on source name/mtime. Imported receipts and
manifests are historical records only; even self-consistent edited
JSON cannot authorize current proof. Existing explicit fresh
cx strict check remains necessary. No digest verification or stale
disk proof cache.

## Implementation stages and gates inside S40 G1

1. Design only now. Reuse actual CX resolved plan/action producer
   and preserve real historical CXC configured inventory authority.
   Export explicit scope/completeness/action IDs only when actual
   source graph exists; do not invent missing current manifest.
2. Small Native read-only projection of one bounded manifest,
   deterministic category counts and exact row identity, actual
   missing/unconfigured counts; optional actual retained receipts
   linked only when recorded context matches. Reuse existing bounded
   JSON reader; refuse budget/ambiguous schema or duplicate identity.
   No compiler or new action execution by inventory.
3. CXC actual typed demand enumeration and instance identity within
   one real selected Program, only after prerequisite proof kernels
   provide actual applicability and complete coverage. Then
   per-scope/action denominator and missing frontier; no generic
   solver, no whole-project Strict or persistent proof authority.

Tests: genuine lane6 historical CX 887/886+PCH, actual CXC
716 configured vs718 declared and two unconfigured roles, actual
focused seven separate; duplicate source in different actions,
overlapping subtool contexts, missing/partial manifest, unknown
target/module classification, exact same and incompatible context.
Actual v1/v2 observed, not-applicable, refused/pending and scoped
Strict records exercise mapping only where identity and scope match;
malformed/mutated copies refuse or unknown, never positive proof.
No invented full-program receipt or typed demand total. Actual
read-only trace zero child/exec/probe/write/embedded reads, originals
unchanged. Measure exact bytes/rows parsed, distinct action/TU/role
counts, coverage joins/unknowns, elapsed and bounded peak storage;
avoid repeated graph scans or unnecessary producer compilation.
Every later code gate needs actual source, unit/instrumentation,
doc and matching Native execution. No S40 completion claim.
