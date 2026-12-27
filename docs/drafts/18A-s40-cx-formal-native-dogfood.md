# S40 G1: actual cx formal source-task dogfood

This scoped integration gate replaces the paused lane5 CP117 system
path draft; that draft is preserved separately. The aim is an actual
source-task proof/observation command, not rebranding a completed
whole-product build or upgrading ordinary Program facts to Strict.

## Actual source/command scenarios (unmeasured)

Use the installed matching CXC and the actual CX command artifact
explicitly supplied by the verified producer. Execute genuine
cx formal source tasks only, with the real compiler selected explicitly.
The G1 actual CXC sources remain the authoritative fixtures:
- observe-positive: native_expected_return/provider.cpp + consumer.cpp,
  actual bounded normal caller Program observation. Actual observed
  ordinary group still pending final admission (exit3).
- observe-unguarded, observe-wrong: same real provider and actual
  unguarded-caller.cpp/wrong-guard-caller.cpp. Genuine compile-only
  ordinary no-plan controls (exit3 not-applicable); never execute these
  sources. Each fresh CXC facts object and formal rows checked.
- strict-safe: actual existing native_strict_scope/safe-addition.cpp.
  Verified-scoped only with fresh accepted CXC safety summary,
  nonzero object, actual machine/object/ABI validity and exact observed
  physical object extent (exit0). No fullStrict claim.
- strict-refused: actual cfg-zero-uninit.cpp, genuine unsafe/uninitialized
  CXN1003 source diagnostic (exit1); must not publish object.
- strict-pending: actual abi-unknown-extern.cpp, CXN0001 unsupported
  closed-world ABI (exit3); must not publish object.
- strict-semantic-refused: actual template-deduced-mismatch.cpp,
  real compiler frontend semantic failure (no accepted Strict safety
  summary, no object). Refusal must not be upgraded to verification.
- missing-source: intentionally nonexistent source within the fresh
  test output root. CLI must return invalid invocation2 without
  attempting compiler, creating source, or publishing object.

The existing real CXC fixtures are not copied/shaped to fit the
observer. This is seven distinct compiler actions, eight CLI actions
total; no direct replay of prior raw, linking, target execution,
unsafe execution, host fallback, mock compiler, network or extra
source attempt. The actual command wrapper uses lane6's common
ActionLedger for fresh exact input/output provenance and records one
strace per task, actual pinned execveat FD-resolved executable/arguments and fixed child
LC_ALL=C/NO_COLOR=1 environment, no shell or extraneous
process/network activity. Necessary actual selected metadata probes (if any) are
reported separately and counted against total external invocations, not
hidden in the seven compiler actions. Missing source has zero probes.
Cases stop on genuine first mismatch.
Each retains actual raw stdout/stderr, command event, compiler reports,
object where applicable, task output/status and explicit observed/
expected-refusal/pending ledger disposition. Lane4 presentation
consumes the same real receipts (no duplicate compile). No
ordinary observation is final Strict admission; no full CX or CXC
product or self-bootstrap generation is claimed.

Text-mode actual observe-positive and strict-safe/refused/pending retain the
same canonical receipt as the four JSON-mode cases. Lane4 presents these
same raw outputs; no semantic compile repeated.
The trace environment is bounded and contains no inherited credentials. The
actual Native process child executes only the selected pinned fd with
AT_EMPTY_PATH; no PATH lookup or shell.

The actual source command uses selected metadata --backend=native
--version --json and sdk inspect --root PREFIX --target linux-x64
--json --component freestanding-runtime; both successful metadata probes
must exactly match the raw receipt and traced pinned argv. The compiler
action uses the exact selected C++23 flags and -fcx-safety-report= in
Strict, -flto=full --emit-program-facts= in observe. Expected total is
8 real CLI operations + 14 actual metadata calls + 7 actual compiler
actions = 29 traced product invocations, with the missing-source action
contributing only one CLI execution. receipt.json and actual raw
version/sdk/compiler streams plus individual CXC object and reports
remain in the fresh task subdirectory.


## CP118 first actual Native CLI transaction (incomplete gate)

The focused Native CLI image (287128 bytes) was internally linked from five
matching retained Native objects. This is not a whole-CX product or Strict
bootstrap. With the selected actual CP117 process-runtime CXC (37367176 bytes)
and the exact existing provider/consumer sources, the first new CLI
observe-positive task exited 2 (invalid) instead of the required 3 (pending),
in 0.315364605 s. Its actual message was "selected CXC/SDK discovery did not
match the Native capability". The ledger stopped on that process result
before any evidence observer assertions; the other seven tasks were not run.

The captured process trace (2291 bytes) contains one successful CX execve
and two successful exact selected CXC descriptor-bound execveat invocations,
with the explicit child environment LC_ALL=C and NO_COLOR=1. Both discovery
probes returned 0, launchResult 0, phase 9, with measured elapsed times
0.020381102 s (version) and 0.113901212 s (SDK). The actual retained version
and SDK stdout contain 4071 and 14837 bytes respectively; both stderr files
are empty. There is no connect event or extra process in this actual trace.
The CLI receipt is 2641 bytes and explicitly records discoveryActions=2,
compilerActions=0, compilerExit=null, fullStrict=false, scopedStrictAccepted=false
and finalAdmission=false. No compile stdout/stderr, Program report, or object
was created. Thus no successful fresh Program transaction, no bounded
observation status, no Strict admission, no target execution, and no semantic
dogfood/presentation pass are claimed here.

All live output was written on the native WSL filesystem at
work/cp118-native-cx-formal-integration/receipts. The exact failed transaction
was then copied once and read back byte-for-byte at
/evidence/S40/receipts/native-cx-formal-integration-cp118 (9 files, 33585 bytes),
including the original failed-process ledger. The first refusal is retained;
there has been no retry or silent fallback. The next scope must identify
the actual discovery predicate disagreement before any new transaction.


## CP118 corrected actual Native source-task dogfood: 8/8

After the SDK driver-work/extent contract correction, exactly two affected
Native command/evidence TUs were rebuilt and three matching objects retained.
The corrected focused CLI was internally linked (287128 bytes). The new
transaction uses that image and the same actual selected CP117 process-runtime
CXC (37367176 bytes). The first refusal above remains archived; it never
reached compilation. No previous successful case was repeated.

The new joint observer exited 0 after all eight expected cases passed:

| Actual task | CLI status / exit | Outer wall seconds | Actual CXC exit / seconds | Actual artifacts |
|---|---|---:|---|---|
| observe-positive | pending / 3 | 1.124759579 | 0 / 0.749803143 | Program 152990 B; ELF 4592 B |
| observe-unguarded | pending / 3 | 1.118741265 | 0 / 0.695389505 | Program 82907 B; ELF 4256 B |
| observe-wrong | pending / 3 | 1.180323117 | 0 / 0.777349560 | Program 97835 B; ELF 4800 B |
| strict-safe | verified-scoped / 0 | 4.756761631 | 0 / 3.362565448 | ELF 2120 B; safety 12548 B; typed 4431 B; dependencies 851 B; diagnostics 388 B |
| strict-refused | refused / 1 | 7.849811569 | 1 / 3.060879577 | safety 12813 B; diagnostics 707 B; no object |
| strict-pending | pending / 3 | 6.327998290 | 1 / 2.489544104 | safety 12847 B; diagnostics 752 B; no object |
| strict-semantic-refused | refused / 1 | 0.874111930 | 1 / 0.339296590 | diagnostics 1161 B; no safety/object |
| missing-source | invalid / 2 | 0.070343795 | no action | no task directory or compiler/probe outputs |

The fresh three actual completed CXC Program transactions (not the prior
timeout-origin reader input) have exact report source groups and genuine
ELF64/x86-64 ET_REL objects. Their report envelopes are complete=false,
ordinary observation only. The positive raw formalProof has the five bounded
obligations observed and the five wider obligations pending; both no-plan
controls actually have five not-run and five pending, never admission.
The observed scope is native.expected.normal-caller.v1. All three CLI exits
are therefore pending 3, with finalAdmission=false.

The safe source's actual Strict report is accepted, with one function,
zero unsafe/errors and validatedLowIR, validatedMachine, validatedObject
and validatedABI all true, checked against its real physical object and
dependency/typed/diagnostic facts. Only that task reports scopedStrictAccepted.
The uninitialized scalar is actual CXN1003 at 4:12, unsupported=false; the
unknown external call is actual CXN0001 at 2:19, unsupported=true; the
frontend control is a genuine semantic "no viable function for the call"
with written-token 3:21..24. Those three emit no object and cannot claim
accepted scope. The absent-source case runs neither discovery nor CXC.
Every task retains fullStrict=false and finalAdmission=false.

The actual process and evidence observer reconciled 8 CLI operations,
7 compiler invocations, 14 metadata invocations and 29 total external
exec invocations. Only exact pinned selected CXC descriptor-bound children
with fixed LC_ALL=C/NO_COLOR=1 are accepted; no shell, fallback or connect
event was observed. No generated object was linked or executed. The measured
gate establishes genuine focused Native source-task functionality, not full
CX CLI or compiler admission, general Strict proof, a Native Strict
self-bootstrap generation, or an S40 release.

The original fresh native-local receipt directory is
work/cp118-native-cx-formal-integration-sdk-driver-fix/receipts. It was
copied once and byte-readback verified at
/evidence/S40/receipts/native-cx-formal-integration-sdk-driver-fix-cp118
(91 files, 868908 bytes), including formal-actions.json and
formal-integration-observations.json, actual stdout/stderr, trace and
all task artifacts. Presentation checks consume these same raw receipts;
no semantic case replay is necessary.
