# S09 · Native typed LowIR and CFG — joint actual receipt

Actual acceptance 2026-12-26. Both source repositories contain the scoped implementation, unit and instrumentation sources, and documentation. The final exact shared Native compiler and LowIR reader, and the real CX production build on Thinkbook/WSL, passed the current repository dogfood. No Hosted frontend, external compiler/linker fallback, GitHub Actions, GPU, or claims about later stages.

## Source and strict-safe gate

- CXCfronted lowers the typed, bounded scalar subset into validated real LowIR/CFG. Public `--emit-lowir` uses actual Native lowering, validates before an atomic streaming output transaction, and refuses source/header output aliasing and invalid IR.
- Branch joins and zero-trip loops use real definite initialization; counted loops must prove bounded progression and nested budget, mutation or aliasing of the induction owner fails closed. Named control transfer requires the actual active target. Repeated loop-local scalar declarations require actual initialization: the current IR has no per-lifetime reset for an uninitialized recycled storage slot. Unproved loops, unsupported transfers, unsafe dependent reads and excessive slots are rejected without usable artifacts. These are scoped new strict rules, not full C++ lifetime/ownership support.
- CX consumes only the actual `native-cfg-scope-v1` proof and validated LowIR with required graph and initialization coverage; earlier/Hosted, inconsistent or unsafe proofs are refused. The independent checked-in two-TU user fixture distinguishes named outer transfer from nearest-loop transfer.

## Actual tests, final source

- CXC relevant original PA8/PA10: **17/17**. Direct typed unit **126/126**, Native CLI **133/133** (50 genuine native ELF internal link/run, 63 strict rejects and 20 frontend rejects). Direct CPU solver unit and public transactional report/reader-writer unit exit 0. The 64-node chain transfer count is 127, 126 incoming edge reads, 447 actual schedule-node steps, 189 actual schedule-edge steps, 65 logical rounds. Original CPU solver unit 411ms and report/atomic transaction unit 1235ms observed.
- Independent CFG/LowIR instrumentation **8/8**, including valid phi and real malformed/dangling/missing-predecessor rejection, definite-init negative and 1025-slot resource cap rejected before graph construction; a typed two-TU emitted and re-read IR retains 788 blocks / 1047 edges / 1581 instructions.
- CX independent fixture pure unit **37/37**; canonical proof-consumer unit passed. Joint default native user project linked and ran **42**, validatedLowIR=true, graph nodes/edges 8/6, transfer/read 9/7, scheduleNode/Edge 30/9, rounds 3. Old SDK/Hosted and four negative paths fail without fallback.
- Joint two-TU independent native executable linked internally and ran **42**. Each TU: loopProofChecks 2, controlTransferChecks 2, cfgNodes 54, cfgEdges 59, cfgWorkSteps 70, cfgEdgeWorkSteps 77, cfgRounds 16, scheduleNodeSteps 265, scheduleEdgeSteps 134, blocks 25, instructions 53, validatedLowIR=true. Four same-path negative cases: merge 5:12 CXN1003, loop 7:12 CXN1003, unproved loop 4:5 CXN0001, invalid jump 4:9 frontend rejection; no usable object/sidecar/link/stale app; each restored and ran 42. Actual 20 compile / 6 link / 5 app actions; elapsed 5.550561273s.
- Eight real exec audit cases (4 CXC + 4 standalone LowIR) pass with no external fallback; exact final typed shape above and strict counters below, unsafe read at 330:10 and slot-limit reject.

## Actual efficiency and build time

Same 256 sequential diamonds, 70 slots, two proof partitions, 3096 graph nodes / 3606 edges and exactly 2056 logical synchronous rounds. Final sparse synchronous work queue preserves convergence, max-round failure and safety. The directly measured repeated full-sweep hotspot was replaced, not a speculative or unrelated baseline.

| Observed counter | Initial | Final |
| --- | ---: | ---: |
| Physical transfer executions | 3,182,688 | 6,174 |
| Incoming edge reads | 3,706,968 | 7,196 |
| Added scheduling node steps | 0 | 21,620 |
| Added scheduling edge/index steps | 0 | 10,802 |
| Inclusive counted operations | 6,889,656 | 45,792 |
| One observed analysis elapsed | 80.780203ms | 20.485609ms |

Inclusive measured work fell **99.335%**. The observed single-run elapsed dropped **74.64%**, not a generalized benchmark or claim about all workloads. The unsafe merge retained 2060 logical rounds, exact 330:10 and the same rejection, inclusive work 6,901,000 to 45,813 and observed time 78.157867ms to 18.986237ms. The 133 exact CLI cases' aggregate node work 6492 to 1303, edge work 6509 to 1280, logical rounds exactly 441; final direct/CLI test elapsed 6.049s/3.268s.

CXC actual initial shared build 155 CXX TU / 103.132910s; final affected shared build 152 CXX TU / 101.469419s. The local CX previous configuration, lower objects and PCH were externally lost. A legitimate fresh isolated CMake 4.1.2/Ninja 1.13.1/GCC15 Release -O0 -g0 -DNDEBUG graph recovered configuration in 9.469s and actually completed all 911 actions, 972.222578141s, genuine final link 20.716s. This is a recovery build, not a routine incremental speed comparison; verified actual dependency inputs were not skipped. Default project measured actual build 493482us, compile unit 254529us, link 57471us. New real build cache is being persisted for the next current stage.

S09 only: bounded procedural typed lowering and truthful validated low IR/CFG. No claims for general C++ object/lifetime model, new machine emitter, ABI, complete SDK, S26 TU incremental product, or S40 full self-host. 
