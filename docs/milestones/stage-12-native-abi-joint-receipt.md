# S12 · Native ABI and symbols — joint actual receipt

Actual acceptance 2026-12-26. Both repositories contain current Native implementation, unit and instrumentation tests, scope documentation, and genuine shared local dogfood. Current x86-64 SysV and typed Itanium/C symbol scope only; no GitHub Actions, no Hosted/third-party compiler fallback, no new S13 linker, S14 runtime, S20 generic interprocedural safety, or full ABI claim.

## Source and strict-safe contracts

Actual typed FunctionEntity and signature are bound to physical LowIR symbol identity, cached Itanium or C name, selected MIR incoming/result parameter parts, actual outgoing call and return facts, and retained ELF symbol binding/visibility. Actual code uses incoming registers and eight-byte stack slots, exact selected direct target, outgoing reserve/store/aligned restoration and return shape; same CXC machine/object and typed/CFG/class proofs from S11/S10 retained. Current Strict fixed scalar int/unsigned int/bool/void uses real six-GPR and excess stack layout. The real ABI representation of bool is u8, rather than SSA i1; accepting precise selected representation corrects the observed false refusal without loosening actual widths or unknown signatures. Unknown/non-SysV conventions, unproved direct external calls (including an other-TU definition), variadics, pointers and unsupported attrs are refused until actual evidence supports them. Stack accounting is bounded with safe wide arithmetic before displacement narrowing. Explicit weak/asm/naked/noreturn rejected in supported Strict scope; ordinary templates retain normal COMDAT.

CX canonical native-abi-scope-v1 consumes actual ABI function/call/parameter/register/stack/stack-byte/return/symbol/mangled/C-linkage counts, validatedABI, required consistency and prior real machine/object/source/runtime/init evidence. Missing or contradictory proof, earlier scope and Hosted fail closed. Ordinary Native mixed GP/SSE, memory argument and hidden result ABI interoperability tested separately; no claim these are Strict-proven or full ABI. The independent GCC reference partner is a separately identified ABI test object only, not compiler or linker fallback. Primary Native object remains the same in both real internal link combinations.

## Actual gates

- Scoped original PA9/25/27/28 cases **21/21** on final shared artifact. Actual C/Itanium symbol+internal link/run42: 4 functions, 3 calls, 6 register positions, 12 return checks, actual object3384 bytes. S11 real object verification and O0/O1 ELF persistence regression exit0; report unit passed.
- Typed Strict unit **155/155**, actual MIR ABI in-memory unit **26/26**, actual CLI **163/163** (58 valid Native ELF internally linked/executed, 81 Strict rejects, 24 frontend/route rejects). Actual 8-parameter example2fn/1call/16 incoming+outgoing positions/12 register+4 stack/32 bytes/6 returns; typed linkage/bool/u32/i32 case4fn/3call/6regs/12returns/2 mangled+2 C; explicit SysV positive2fn/1call. 58 positives aggregate90 ABI functions/39 calls/75 total positions/71 register+4 stack/32 bytes/258 return checks/90 symbols/31 mangled+59 C entries. Final actual source unit6.633s/MIR ABI5.440s/CLI3.907s.
- Independent ordinary Native actual ABI interoperability **11/11**, actual direct planner **7 valid layouts + 3 resource-bound rejects**. Native primary and Native compiled partner internally link/run42, then same exact Native primary with only independently compiled GCC reference partner internally link/run42. Both directions actual GP8/SSE9/mixed16, mixed/pair/SSE/hidden result/memory spill. True typed LowIR lowered hidden-result ptr24/exclusive-result/memory24/void/call facts; actual lowered_sret2 distinct from raw classifier sret0 (the planner's direct sret layout unit separately passes). Bad layout2:1 and C linkage conflict2:19 precisely reject.
- CX pure fixture **46/46** and canonical consumer direct unit pass. Actual repository default run42, validatedABI/LowIR/Machine/Object true, abiFunctions2/calls1/symbol2/mangle1/CLinkage1/return5; real build198404us/unit92036us/link39009us. Actual independent 2TU Strict project each abi3func/4calls/30params=24register+6stack/48stack bytes/22returns/3symbols; true ET_REL3552/3544 bytes. Read-only actual symbol/reloc confirms two calls each to defined eight-parameter same-TU callee, real internal linking and run42. Three exact same source negatives external4:12, variadic2:1 and pointer2:1 CXN0001; all no usable obj/sidecar/link/stale and same-path restore42. Actual16 compile/5 link/4 app elapsed3.739626964s.
- Separate explicitly ordinary Native cross-TU actual provider/consumer objects960/1200 bytes, actual matching undefined/global defined mangled function _Z10abi_bridgeiiiiiiii and two cross-TU relocations; internal link/run42, 2 compile/1 link/1 exec, elapsed0.080145188s (whole fixture3.819838821s). Not a Strict admission or an automatic fallback.
- Final WSL actual ABI audit passed: observed 10 Native-path execs (7 CXC, 1 ABI unit, 2 generated apps) and separately identified 5 GNU reference execve records (3 successful processes, 2 unavailable assembler-path attempts), actual both internal linker pairs return42. Native primary actual 306 requests/153 cache hits/172 layout builds/40 eightbyte visits/lowered_sret2/219 GP/53 XMM/146 stack parts/16816 stack bytes/205 real relocations/7 mangled; Native ABI partner44 requests/22 hits/39 builds/72 reloc. Correct rejection and evidence for actual layouts and reference separation. No external frontend fallback in the actual Native pipeline.

## Measured efficiency and build

Actual same workload of 128 repeated 128-byte by-value arguments showed needless eightbyte traversal for a class already determined to be memory-passed. Real deterministic classification guard moves earlier only when the same legitimate classification is already decided, retaining type/layout/resource checks.

| Same observed primary workload | Initial | Final |
| --- | ---: | ---: |
| Actual eightbyte visits | 2,126 | 40 |
| Actual layout builds | 172 | 172 |
| Actual memory/stack parts | 146 | 146 |
| Stack bytes | 16,816 | 16,816 |
| GP / XMM / result parts | 219 / 53 / 157 | 219 / 53 / 157 |
| Actual object relocations / physical symbols | 205 / 49 | 205 / 49 |
| Observed compile elapsed | 15.839849ms | 15.751445ms |
| Observed select elapsed | 2.28193ms | 2.23539ms |

98.1185% fewer actual eightbyte visits; observed compile -0.56%, select -2.04% in this one comparison only (a necessary continuation measured18.987777ms). No generalized benchmark claim. Correct memory/stack, return, symbol layout and real interoperability preserved; actual resource rejects retained. Hidden lowered result facts measured separately, not manufactured classifier counts.

CXC actual first shared build144 necessary CXX TU/133.857006s; final actual dependency increment26 CXX TU/18.411506s, admitted -j4 using real available RAM/cores, not a controlled comparison. CX regular incremental **7/7** normal required actions (6 TU + standard link) using complete same-config actual PCH139523918 bytes and dependency cache; actual configure0.019045091s no work, compile through18.509s, link9.524s, total28.087816376s. Complete actual cache archive302766695 bytes in12.043050440s. All four current gates passed with actual source/test/draft before compile and verified final real outputs.
