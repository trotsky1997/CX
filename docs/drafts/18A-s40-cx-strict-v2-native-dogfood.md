# S40 G1: actual Native cx strict v2 source-task and read-only view dogfood

This is an isolated test draft, not measured results or a formal-stage gate
completion. The breaking public entry is cx strict; the old cx formal entry
must be rejected. The only fresh compiler work is the genuinely changed
named v2 tasks and actual CXC rule registry, not an unrelated replay of
already verified v1 cases.

## Actual task gate

Use the selected real matching packaged Native CXC and linked focused Native
CX CLI, no mock, shell/host compiler fallback, speculative graph or synthetic
proof. Run five compile-only tasks through the actual public route:

- observe-positive: original real provider/consumer, compiler rc0, CLI
  pending3; exact actual preopt Program report, five observed and five
  pending obligations with genuine producer rule graph.
- observe-unguarded: same provider with the genuine unguarded caller, compiler
  rc0, CLI pending3; exact actual no-plan and same producer catalog, no
  admission.
- check-safe: actual safe-addition, verified-scoped0 only on true report,
  physical ELF, typed/dependency/diagnostics and accepted exact safety scope.
- check-refused: real cfg-zero-uninit refusal, CXN1003, unsupported false.
- check-pending: real abi-unknown-extern refusal, CXN0001, unsupported true,
  CLI pending3, no output object.

The gate reuses the previous successful observer's real physical and raw
compiler report checks and additionally requires the v2 task schema and the
actual producer ten-row graph, exact prerequisite/requirement/revision and
diagnostic vocabulary. The graph is a catalog, not proof. Each real task
has two actual pinned CXC metadata actions and one actual pinned compilation,
with fixed child environment, selected SDK identity and no target execution.
All task fullStrict/finalAdmission remain false.

## Historical views (read only)

The verified v1 original local receipt tree from the actual CP118 joint gate,
not its relocated archive or any timeout-origin partial Program, is the
historical input. A byte-exact copy is also valid only as recorded history.
V1 rules report unavailable; old successful scoped safety is explicitly
historical, never current admission. V2 inspector uses only actual new
producer metadata: the positive recorded frontier has two engineering
candidates ready pending (provider machine and exceptional control/lifetime)
and real edges blocked; the unguarded no-plan has
no ready obligation. Both --next text and JSON views expose the same
historical-only scope. V2 rules must exactly project the actual raw catalog.

Compare the same actual v2 receipt against itself (ten unchanged transitions),
compare two genuine different recorded ordered source groups (incomparable),
compare actual observe versus check scopes/operations (incomparable), and
compare v1/v2 schemas (incomparable). An additional explicitly labeled
comparator-only mutation of a copy changes the recorded include flags
coherently in both argv fields; it is not actual compiler output and must be
incomparable, never proof. Malformed/truncated JSON, invalid role path and
inconsistent compiler-action provenance are rejected copies. Never modify
the original v1 or fresh v2 artifacts to create test controls. The retired
cx formal alias is rejected without launching a compiler or metadata probe.

The view observer traces actual execs, child creation, opens, writes, file
mutation syscalls and network connect. It requires exactly the CLI process,
no child/probe/target, no write-capable file open or file mutation and writes
only to inherited stdout/stderr. Actual original task artifacts and mutation
control inputs are byte/identity checked before and after every view.
These queries never validate current source contents or claim typed reuse;
there is no same-time-edit reuse claim in this implementation.

Use a fresh native WSL local output directory, record actual rc before
assertions, stop first genuine mismatch, preserve raw receipts. No old
successful execution replay except the five explicitly changed v2 tasks.
Expected action budget (not measured): 23 CLI, five compile, ten metadata,
38 total execs, 18 query/alias actions, zero targets. Presentation checks
consume the same actual raw output; no duplicate semantic actions.


## CP119 measured actual result: 23/23 cumulative PASS

The actual new focused Native CX image (422296 bytes, seven matching TUs
and Native internal link) used the actual selected CP119 rule-registry CXC
(37381176 bytes). Five genuinely changed public v2 source tasks passed:

| Task | CLI status / exit | CLI wall seconds | CXC exit / seconds | Actual evidence |
|---|---|---:|---|---|
| observe-positive | pending / 3 | 1.169370760 | 0 / 0.683077978 | Program 156866 B; ELF 4600 B |
| observe-unguarded | pending / 3 | 1.168945160 | 0 / 0.665553853 | Program 86793 B; ELF 4264 B |
| check-safe | verified-scoped / 0 | 0.884827420 | 0 / 0.306121124 | ELF 2120 B; safety 12548 B; typed 4431 B; dependencies 838 B; diagnostics 388 B |
| check-refused | refused / 1 | 1.232985740 | 1 / 0.450502081 | safety 12813 B; diagnostics 707 B; no object |
| check-pending | pending / 3 | 0.873540276 | 1 / 0.387742917 | safety 12847 B; diagnostics 752 B; no object |

Both genuine new Program reports preserve complete=false and exact ordered
sources. Positive has five observed and five pending; unguarded has five
not-run and five pending. The actual new producer graph (ten rules, same
catalog in both reports) matched every exact prerequisite, requirement,
revision and diagnostic category row. The v2 receipt and rules view project
that recorded graph unchanged. Safe's actual accepted safety summary binds
the real ELF and typed/dependency/diagnostics. The two refusals retain
CXN1003 at 4:12, unsupported=false, and CXN0001 at 2:19, unsupported=true.
No target was linked or run by any source task.

The first eight actual historical views passed. The ninth, compare-v2-self,
also returned the intended historical3, comparable=true, zero child/mutation
trace, and ten unchanged transitions. The observer incorrectly expected a
nonempty comparisonReason on comparable success; the actual producer
contract is the empty string. The original observer-failed row and its
successful process/actual stdout/trace are preserved. No product source
changed. The exact observer-only correction (runner 25797 B) permits the
empty reason only for comparable success, requires a nonempty reason for
incomparability, and adds explicit missing-only continuation. All fourteen
original real actions were retained by exact argv/input/output identity and
reobserved from their raw origin. The nine unattempted query/alias actions
then ran once, without replaying any original process.

| Historical query or old alias | Actual exit | Wall seconds |
|---|---:|---:|
| inspect-v1 | 3 | 0.118244585 |
| inspect-v1-next | 3 | 0.115533223 |
| inspect-v1-safe | 3 | 0.116830058 |
| rules-v1 | 3 | 0.117281539 |
| inspect-v2 | 3 | 0.216618110 |
| inspect-v2-next | 3 | 0.221374353 |
| inspect-v2-no-plan | 3 | 0.215393055 |
| rules-v2 | 3 | 0.220519803 |
| compare-v2-self (retained, no replay) | 3 | 1.279673866 |
| compare-v2-sources | 2 | 0.315322550 |
| compare-v1-v2 | 2 | 0.265288965 |
| compare-v2-scope | 2 | 0.265341115 |
| compare-mutated-flags | 2 | 0.366197661 |
| inspect-v1-copy | 3 | 0.114792914 |
| inspect-invalid-json | 2 | 0.032234724 |
| inspect-invalid-path | 2 | 0.064356527 |
| inspect-invalid-provenance | 2 | 0.064432808 |
| old-formal-alias | 2 | 0.016129362 |

V1 graph is unavailable, even for its actual historical accepted Strict
scope, and the relocated bytecopy remains historical only. Actual V2 next
has two ready pending engineering candidates (same-program-provider-machine
and exceptional-control-lifetime), three blocked pending nodes, and no
current proof. The genuine unguarded no-plan has no ready candidate.
The exact self-comparison records all ten unchanged states/reasons.
Actual incomparable reasons are "recorded source identity or order differs"
for distinct genuine source groups, "recorded schema or operation differs"
for different genuine schema/operation/scope, and "recorded compiler flags
differ" for the explicitly labeled comparator-only mutation (never a new
compiler transaction or proof). The three distinct invalid copy reasons
are "malformed or ambiguous historical JSON", "unsafe or inconsistent
recorded output role path", and "inconsistent recorded action identity".
The old public cx formal alias is invalid, with no compiler or discovery.

Actual cumulative counters are 23 CLI actions, five CXC compilations, ten
metadata probes, 38 total external execs, 18 read-only query/alias actions,
zero target actions. Every query/alias trace showed exactly one CLI exec
with zero child, compiler/probe, connection, write-capable open or file
mutation, only inherited stdout/stderr writes, and no recorded embedded
source/sidecar open. Retained actual and mutation input bytes and file
identities remained unchanged. All view outputs are historical=true,
currentProof=false, fullStrict=false, finalAdmission=false; only the actual
fresh safe check has scopedStrictAccepted=true. Old alias is not a view.
No typed reuse or same-time-edit proof is asserted.

The actual native-local first and missing-only continuation roots are
work/cp119-native-cx-strict-v2-integration/receipts and
work/cp119-native-cx-strict-v2-integration-resume/receipts. Both copied once
and byte-readback verified at
/evidence/S40/receipts/native-cx-strict-v2-integration-cp119 (97 files,
1474665 bytes) and /evidence/S40/receipts/native-cx-strict-v2-integration-resume-cp119
(29 files, 1043134 bytes). The continuation ledger records all 23 original
actual actions with rawOrigin per action and retainedFrom for the 14
retained actions. Presentation consumes the same actual evidence. This is
the actual focused Native source-task and read-only API, not full CX, full
Strict admission, a Native Strict bootstrap generation, or S40 completion.
