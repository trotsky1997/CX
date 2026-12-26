# S11 · Native machine code and target object

Base official milestone/0.1.0-m2-s10. S11 four scoped gates actually passed. Native-first, strict-safe-first, efficiency-first. 03B PA24/PA29: actual machine lowering, instruction encoding, ELF relocatable target object, actual sections, symbols, relocation metadata and verified executable output. Use the existing Native backend and internal link path; no external compiler, assembler, Hosted or fake object fallback. S12 ABI and symbol conventions, S13 internal linker expansion, S14 runtime and later targets remain frozen.

## Six unique current-stage deliverables
- [x] CXCfronted actual typed LowIR-to-native machine selection/encoding and validated object construction. Real emitted instruction bytes, section/object fields and relocation records, supported executable behavior, precise unknown rejection, selected PA24/29 original tests, actual work/time. Sole shared CXC build.
- [x] CX independent user two-TU fixture for meaningful Native encoded arithmetic, control flow and source-proven direct call/relocation where supported, actual internal link/run and genuine object metadata. Current unsafe/unproved inputs fail closed without object/link/stale output, exact restore42. Unit/trace/draft.
- [x] CX unique consumer of real native-machine-scope-v1 evidence: accepted actual object machine output, required measured machine/target facts and previous typed/CFG/object/source/runtime proof, invalid or missing facts and earlier/Hosted refused. Actual unit/current user gate.
- [x] CXC actual machine/target safety policy and precise diagnostic/source tests: valid typed operand/width/target/resource and object constraints, fail closed on unsupported form or invalid data. Controlled invalid object/operand test fixtures must be rejected safely; no malformed executable execution. Preserve previous Strict and correct raw/typed boundaries. Disjoint policy sources.
- [x] Independent actual native instruction and emitted target structural reader, relocation and section shape checks, true runtime positive and controlled invalid reader negatives, actual node/instruction/code size/object resource/work/elapsed instrumentation. Measure and address concrete current hotspot only. No S12 ABI/new linker work.
- [x] Shared actual official CXC/CX build and genuine default plus independent two-TU machine/object dogfood, real reader/exec audit, normal same-config S10 concrete PCH/object cache reuse and actual required actions/build/link times. Persist current complete cache after final source.

Speed: coordinate producer/consumer contracts and disjoint sources, freeze code, tests and draft before shared builds, then run actual tests on exact final binaries. No speculative optimization or unrelated baselines. No old CLI/shim/backward compatibility, hash verification, cross-review, GitHub Actions or new stage before both S11 source releases after all four gates.

[Joint actual receipt](stage-11-native-machine-joint-receipt.md).
