# CX Strict: reusable S40 Native evidence and rule inspection

This is the current public command family. The former cx formal
entry is retired, not an alias. Its [V1 evidence and measurements](formal-s40.md)
remain historical. The separate [Lean formal proof design](formal.md)
is not delivered by this bounded Native evidence tool. No view,
observation or scoped check claims whole-program proof, a verified
compiler, a Lean theorem, complete ABI, full-project Strict or
Native self-bootstrap.

## Choose a command

    cx strict check SOURCE --cxc PREFIX/bin/cxc --out NEW_DIRECTORY
    cx strict observe PROVIDER CONSUMER --cxc PREFIX/bin/cxc --out NEW_DIRECTORY
    cx strict inspect RECEIPT
    cx strict inspect RECEIPT --next
    cx strict compare OLD_RECEIPT NEW_RECEIPT
    cx strict rules RECEIPT

Add --json for the command's actual machine-readable result, except
inspect --next is text-only and cannot be combined with --json.
The fresh check and observe routes also accept explicitly selected
edition and include options from actual help. The initial observe
scope uses two ordered real C++23 sources; check uses one source.
Choose canonical existing local source/tool paths and a new private
evidence directory each time. Do not overwrite a previous result.
No fresh evidence command silently falls back to a Hosted compiler
or links/runs the supplied program.

Check the focused tool's actual help:

    cx strict --help --json

The dedicated focused help protocol is cx.strict.help.v2, not the
full-main CX canonical catalog. The focused Native entry and the
full main share the command parser; full-main catalog availability
requires the actual full Native main. Help does not invoke CXC.

## Fresh evidence is not a historical view

Fresh check/observe produce actual cx.strict.task.v2 receipt.json
in a new output directory, when the task was established. Keep
actual sources, compiler, selected target/edition/flags, metadata
discovery argv/results, compiler argv/result, raw typed/diagnostic/
program/safety evidence and actual object where produced. Discovery
actions are counted independently from compilation. Existing V1
cx.formal.task.v1 receipts may be inspected historically only;
never relabel a V1 receipt as a current V2 compile.

| Exit | Fresh command result | Meaning |
| --- | --- | --- |
| 0 | verified-scoped check | actual accepted Strict compile-only scoped evidence |
| 1 | refused | actual refusal, not proof of broader unsafety or a waived rule |
| 2 | invalid | request/invocation or missing/malformed/inconsistent required evidence |
| 3 | pending | ordinary observed/not-applicable scope or actual unsupported obligation |

fullStrict and finalAdmission remain false. scopedStrictAccepted
is true only for a real accepted bounded check. An ordinary observed
result may be useful but cannot be taken as a scoped check.

## Inspect, compare and next

Read one actual receipt, not a fabricated report. A receipt may be
copied/moved; its recorded directory and raw role paths are validated
as historical context, not opened or asserted to exist now.
Historical views never invoke the compiler or metadata probes,
link/target or rewrite the receipt. View schema cx.strict.view.v2 distinguishes the view's
own status/exit code from the original task status and original
task exit code. A readable historical view exits3, NOT0 admission.
An invalid or incomparable request exits2. historical=true and
currentProof=false; fullStrict and finalAdmission remain false.
Compiler, discovery and target action counts are zero. Historical
scoped acceptance is the recorded old task fact only.

Inspect displays provenance, exact scope and actual original
diagnostics, plus observed/refused/not-run/pending obligations if
they exist. It does not assert that the source, compiler or raw
report remain current. Inspect --next shows the recorded first unresolved candidate and
refused/blocked/ready pending frontier from actual graph prerequisites.
Only producer-declared pending rows whose direct prerequisites were
observed can be listed ready; historical readiness is advisory, a
fresh proof remains required. A V1 missing graph has a recorded
candidate, never a proved-ready obligation; a V2 not-applicable
scope has no inferred ready obligation. This is not an automatic
compilation, fix, proof or new acceptance.

Compare reads two actual receipts. The comparison requires matching
recorded task schema (V1 versus V2 is incomparable), operation,
compiler/SDK root/sysroot/edition/scope, ordered source paths and
flags, proof/graph metadata and obligation identity. Only exact own
output-role paths in the recorded argv are normalized. Differing or
missing prerequisites make it incomparable, not equivalent.
This validates recorded context only, not current source contents or
compiler identity. A status transition is an observation about retained
evidence, not a proof of source change validity or a proof cache.
A historical comparison must not elevate either receipt into current
Strict admission. Use a fresh explicit check when a new current
result is required.

## Rules and invalidation

Rules projects the actual CXC rule registry / graph associated with
the supplied receipt, not a guessed inventory from CX source or a
generic naming convention. The additive formalProof.ruleGraph has
schema cxc.native-formal-rule-graph.v2, scope
native.expected.normal-caller.v1 and registryRevision=1 for this
initial bounded catalogue. Actual rule definitions have stable id,
implementation, prerequisites, requirements, invalidatedBy and
diagnostics. Actual per-task obligation state/reason is separate
from the registry implementation (active or pending). Active is
not a proof; an observed result applies only to that task and scope.
Pending implementation requirements are not implemented rules.
CXC owns both registry and actual observation; CX only validates
and displays the recorded scopes. A rule revision/dependency change
is material to the recorded context. Do not join unlike definitions
or silently upgrade a pending rule.

The current bounded registry contains these ten ordered rule IDs
(initial implementation and direct prerequisite IDs):

| Rule ID | Implementation | Direct prerequisites |
| --- | --- | --- |
| source-normal-handoff-effects | active | none |
| preopt-caller-abi | active | source-normal-handoff-effects |
| selected-caller-abi | active | preopt-caller-abi |
| physical-caller-footprint | active | selected-caller-abi |
| normal-scalar-control | active | preopt-caller-abi, physical-caller-footprint |
| same-program-provider-machine | pending | source-normal-handoff-effects, selected-caller-abi, physical-caller-footprint, normal-scalar-control |
| same-program-layout-elf | pending | same-program-provider-machine |
| exceptional-control-lifetime | pending | source-normal-handoff-effects, normal-scalar-control |
| general-abi | pending | selected-caller-abi, physical-caller-footprint, same-program-provider-machine, same-program-layout-elf |
| final-strict-admission | pending | normal-scalar-control, same-program-provider-machine, same-program-layout-elf, exceptional-control-lifetime, general-abi |

Each rule's actual requirements and invalidatedBy lists are emitted
by CXC. Examples from revision 1, not inferred additional rules:
source-normal-handoff-effects requires ordered unit provenance,
source semantic identity, normal handoff and projected call effects;
its invalidation covers ordered-source-closure,
compiler-sdk-options-target, semantic-graph, program-lowir and
cfg-ssa-region. selected-caller-abi requires selected MIR call
identity and target register/stack plan, invalidated by
compiler-sdk-options-target, program-lowir or mir-selection.
physical-caller-footprint requires placed machine range, physical
relocation identity and independent decoder; changes to target,
MIR selection or placed object invalidate it. Pending exceptional
control/lifetime requires exception-CFG cleanup and initialization/
ownership/lifetime evidence, and its declared invalidation includes
exception-lifetime and strict-policy. Final strict admission has
actual-strict-gate as required evidence and compiler-sdk-options-target/
strict-policy invalidation; it is pending, not implemented.
The direct prerequisite list also means its dependents need actual
matched evidence; the registry is not an automatic invalidation engine
or permission to reuse earlier proof.

Diagnostic categories CXN0001 (unsupported) and CXN1003
(possibly-uninitialized-read) in the catalogue are category
definitions, not necessarily findings emitted for the receipt.
Read actual emitted diagnostic and obligation rows separately.

An old V1 receipt without a graph must report graph unavailable,
never invent a rule mapping from a diagnostic or obligation name.
A missing or invalid actual graph is not evidence of zero rules.
For current evidence, preserve the actual source/compiler identities,
ordered prerequisites, graph schema and rule revisions; a change
or missing evidence requires a fresh check/observation, not automatic
reuse of a historical status. The tool is not a proof cache,
universal rule coverage guarantee or authorization to skip actual
compiler safety checks. Historical views never upgrade admission.

## Acceptance and limits

The V2 presentation gate reuses the actual semantic/query receipts
from developer tests; no repeated compile, metadata probe or historical
query for cosmetic validation. Focused help is the separate actual
CX-only invocation. Retain actual process exit codes, raw reports
and evidence scope; no fictional JSON, rule counts or success
transcripts. The full main catalog and whole-project Strict
acceptance remain independently gated. Measured results will be
recorded only after the actual V2 gate passes.

## Actual V2 focused Native acceptance evidence

The genuine corrected focused Native CX Strict executable is
ELF422296 B. Actual cumulative dogfood23/23 passed, with 14 original
and 9 resumed action rows. Exactly five fresh compiler actions and
ten actual compiler metadata probes, plus eighteen actual read-only
queries/old-alias rejection. No historical query launched a compiler,
metadata probe or target or mutated evidence files. Actual semantic/
query evidence has 38 total external product invocations; no
accepted action replay. Raw original and resumed ledgers
work/cp119-native-cx-strict-v2-integration/receipts and
work/cp119-native-cx-strict-v2-integration-resume/receipts
(relative to S40 stage root).

Actual retained presentation observer PASS rc0 in0.148043605 s:
all 23 exact task/query/alias presentations, original source and
scope provenance, historical/current flags, actual raw formalProof,
recorded-only graph and prerequisite frontier, V1 graph unavailable,
ten unchanged self-comparison transitions; mismatched source,
schema, scope and altered flags incomparable2; malformed/path/
provenance controls invalid2 and old public formal alias refused2.
Positive graph frontier contains same-program-provider-machine and
exceptional-control-lifetime as historical ready pending candidates,
not current verified proof. Actual fresh check verified-scoped0 only
for the genuine accepted scoped case, other actual refused/pending
results not admitted.

One actual new focused cx strict --help --json invocation PASS rc0
in0.033478075 s, stdout880 B, stderr0, trace291 B sole corrected
CX executable, no CXC or connect. Exact actual help.v2 usage and shared
source registration checked. No replay of any of the 23 actions,
compiler or metadata probe. Raw presentation
work/cp119-native-cx-strict-v2-presentation/receipts.
Combined actual product invocations39 including this one focused
help action; fresh presentation compiler actions zero. Full-main
catalog remains pending, finalAdmission/currentProof/fullStrict
remain false for historical views; these are bounded real tool
and developer presentation gates, not full Native Strict bootstrap.
