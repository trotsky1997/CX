# Archived V1: CX Formal S40 bounded Native evidence

**Historical only.** The public command is now cx strict, with
check, observe, inspect, compare and rules. There is no executable
cx formal alias. The commands, help schema and actual receipts below
document the former V1 focused tool and its retained measurements.
V1 receipts may be read as historical evidence by the current tool;
they do not establish a current proof and have no V2 rule graph.
Use the [current CX Strict guide](strict-s40.md) for all new execution.


This is the developer guide for the first S40 G1 reusable formal
evidence command scope. It is not a delivery claim for the older
[Lean proof design proposal](formal.md), its model/binding/transform
proof grades, lock/cache semantics or example check schema. A bounded
compiler observation is not a Lean theorem proof, a source-to-model
correspondence proof, whole-program verification or Strict self-bootstrap.

## Choose what you need

- Use cx formal observe with the actual source set for an ordinary Native
  compiler evidence observation. It preserves the compiler's actual
  scoped obligations and provenance. Even an observed bounded result
  remains pending for final admission.
- Use cx formal strict with one source to request the actual Native
  Strict compile-only evidence route. A successful scoped Strict check
  requires a real accepted compiler result and retained matching
  evidence. It is not a project-wide Strict result or permission to
  bypass a runtime check.
- Neither command links or runs the supplied program. Neither silently
  falls back to Hosted compilers or invokes an unrequested proof service.

Check the actual focused command contract from the exact executable:

    cx formal --help
    cx formal --help --json

The focused Native entry is not the entire CX executable. It shares
the actual bounded argument parser and command entry with full main.
The dedicated focused JSON help schema cx.formal.help.v1 carries
the actual usage string, including observe PROVIDER CONSUMER and
strict SOURCE. Full-main canonical cx-cli/2 JSON catalog discovery
remains pending the actual full Native main executable; do not
confuse focused help with that catalog. Focused help does not invoke
CXC; the presentation observer performs exactly one actual JSON help
call and checks its usage plus shared source registration.

## Reusable invocation

The following are command templates; choose real source paths, an
existing selected CXC executable and a fresh output directory for each
invocation. They are not captured outputs or a claim that an arbitrary
example is verified.

    cx formal observe provider.cpp consumer.cpp --cxc /path/to/sdk/bin/cxc --out evidence/observation-01
    cx formal strict source.cpp --cxc /path/to/sdk/bin/cxc --out evidence/strict-01
    cx formal strict source.cpp --cxc /path/to/sdk/bin/cxc --out evidence/strict-02 --json

Preserve the exact compiler, edition, include paths and source ordering.
The initial observe route requires exactly two ordered C++ sources
and edition 23; strict requires one source and supports the selected
edition choices. Use supported options from focused help. Do not reuse or overwrite
a previous output directory. Keep the raw CXC diagnostics, typed facts,
program facts or safety reports applicable to the selected command and
the actual produced object/evidence, not only a terminal message.

For the ordinary observation, a two-source provider and caller is one
actual program-facts request, not proof of all translation units or
the linked product. If a compiler report has no applicable theorem/
obligation scope, describe it as not applicable rather than pass.

## Interpret the result

The exit code and recorded evidence must agree. A successful process
launch, a nonempty file, a diagnostic-free ordinary compile, or an
observed machine fact is not by itself a Strict proof.

| Exit | Result interpretation | Developer action |
| --- | --- | --- |
| 0 | actual verified scoped Strict acceptance only | retain source/compiler/evidence; do not claim full Strict or link/target |
| 1 | actual compiler or reported obligation refusal | read the actual diagnostic/refused boundary; fix the actual cause, not the checker |
| 2 | invalid request, invocation, malformed or mismatched evidence | correct input/tool/evidence; no proof or successful result |
| 3 | pending bounded observation, unsupported or not applicable | inspect observed scope and explicit unresolved obligations; do not mark complete |

The task receipt is receipt.json in the fresh evidence directory
(schema cx.formal.task.v1). Its actual operation, status, exitCode,
compiler, sources, directory, argv, raw report paths, diagnostics
and relevant formalProof/safety fields identify the scoped result.
Separate metadata discoveryActions and actual compile compilerActions;
a version/SDK probe does not count as a proof or a compile. Keep
the actual discovery argv and reports as well as the compile argv.
The three explicit booleans are critical: fullStrict and finalAdmission
are false throughout this initial scope, scopedStrictAccepted is true
only for verified-scoped Strict. Ordinary observed/not-applicable
results are pending even when the compiler process accepted them.

In text mode, the status/exit, operation, compiler, each source,
evidence directory, scope booleans and actual obligation/diagnostic
lines are rendered from that same task result. In JSON mode, consume
the single actual task object and independent process exit code;
for an established task it must match receipt.json. An invalid
request before a task directory is established can produce an
error response without a task receipt. Do not infer admission solely
from a label or from the presence of raw facts. Do not fabricate
digests, evidence, theorem names or the set of checked obligations.
A consumer should reject missing or unknown protocol versions;
do not treat incomplete or unrecognized evidence as verified.
An observed bounded fact may be useful even when final admission
is pending. Preserve both its positive evidence and the actual
remaining obligation, and create a fresh output for a retry.

## What remains outside this initial scope

Full-project Native Strict admission, multi-source link/target
execution, whole ABI/runtime/ownership/lifetime proof, Lean statement
replay and proof-dependent optimizer authorization are not implied.
The actual selected CXC report determines which bounded facts were
observed, and which work is still refused, not run or pending.
The CLI provides a reusable developer view of those real facts rather
than reimplementing a compiler analyzer.

The acceptance gate uses real CXC invocations and retained raw
receipts, including success, refused and unsupported/pending controls.
Presentation tests consume those same receipts without replaying
the compiler; one extra actual focused help invocation observes
only CX itself and no compiler. Full catalog discovery is deferred. Scope, measured results and limitations must be recorded
after the actual acceptance gate; this guide does not fabricate sample
JSON or successful execution transcripts.

## Actual S40 focused Native acceptance evidence (bounded)

The corrected actual focused Native executable is ELF287128 B.
Eight real command scenarios passed the designated Native dogfood:
observe-positive pending3 (five actual observed obligations and five
pending), observe-unguarded and observe-wrong pending3/not-applicable,
strict-safe verified-scoped0, strict-refused1, strict-pending3,
strict-semantic-refused1, and missing-source invalid2. Seven actual
CXC compile actions and fourteen actual compiler metadata probes
were retained (29 product execs including eight CLI actions).
No program link or target execution, no full Strict/final admission.
The genuine semantic raw directory is
work/cp118-native-cx-formal-integration-sdk-driver-fix/receipts
relative to the S40 stage root.

Presentation controls use the same actual eight actions (four text,
four JSON). Exact text provenance/status/scope/obligation/diagnostic
lines and machine result equality to retained task receipts passed,
including exact raw CXC formalProof. One actual focused JSON help
invocation returned rc0 in0.033524810 s, stdout639 B,
stderr0, trace303 B with sole actual CX executable, no CXC invocation
or network connect. Actual help schema cx.formal.help.v1.
The first presentation observer failed after the actual help due to
an escaped regex; first read-only resume reached an escaped usage
literal assertion. Both raw observer failures retained, no help or
compiler replay. Raw work/cp118-native-cx-formal-presentation and
work/cp118-native-cx-formal-presentation-retained-help.

Corrected read-only presentation resume PASS rc0 in0.077517732 s:
retained 8 semantics, 7 compiler actions, 14 discovery actions,
one retained actual help, zero fresh help/compiler/probe actions.
Raw work/cp118-native-cx-formal-presentation-retained-help-final/receipts.
This is a real scoped Native focused command, not the complete Native
CX main or full canonical catalog; finalAdmission and fullStrict
remain false. The broader proof tooling and whole-project safety
remain separate outstanding work.
