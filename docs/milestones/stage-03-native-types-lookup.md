# S03 · Native type identity and name lookup

S02-r3 officially passed; base milestone/0.1.0-m2-s02-r3. Only S03 is active, per newly decomposed 64-stage roadmap. Native-first, strict-safe-first, efficiency-first. Canonical native-types-scope-v1 with real typed semantics and proof counts. Do not implement conversions/overload (S04), templates (S05+), full ABI/SDK, module BMI or Core. Existing S01/S02 arithmetic, initialization and readonly lifetime proof restrictions must remain, with no Hosted fallback or old CLI compatibility.

## Six current-stage independent deliverables
- [x] CXCfronted PA6 scoped type identity, declaration types, lexical/entity/namespace name lookup, cv/alias and typed facts; only exact type-safe code in scope. Real parser/sema source and actual native compiled/linked executable behavior; typed lookup/resource work counters and bounded diagnostics.
- [x] Independent pure CX Native Strict two-source user project exercising actually supported scope/alias same-type lookup and rejected wrong name/type or unsafe state; real no-output/sidecar/link/stale-exec and recovery. Unit/instrumentation test source plus draft.
- [x] CX canonical Native Strict default consumer for real current scope/type and lookup counts/precise source diagnostics. Invalid/missing/unproved report or old SDK rejected before emitting usable artifacts. Real unit and user CLI.
- [x] Native Strict current typed name/type identity and safe use/ownership rules, actual typed facts; protect existing S01/S02 rules. Unproved semantics (including conversions/overload beyond scope) explicitly reject. Real unit and actual positive/negative driver tests.
- [x] Native lookup/type identity efficiency instrumentation: actual work counters, repeat equivalent type identities/queries (reuse only when proven), bounded input/nesting/diagnostic cost and fail-closed. No unrelated baseline, speculative micro-optimization or future functionality.
- [x] Shared exact production CX/CXC incremental compile and joint real Native user tests with source positions, safe accepted/rejected programs, actual emitted ELF/inner link/execute, process trace without external frontend. Actual required build actions/semantic work and resource receipt, no repeat full rebuild.

Each requires function source, corresponding unit and applicable real instrumentation tests, documentation draft, actual successful compile/run. Make source/test/draft ready before compiling; share production compiler and cache, no duplicate compiles. Stage-only PR, source release and milestone after all six actual pass. S04+ frozen.

All six scoped requirements passed, including actual checked-in CX dogfood compilation and execution, and real efficiency measurement/in-scope corrections; see [joint receipt](stage-03-native-types-joint-receipt.md). This is not full S40 selfhost. S04 remains outside this stage.
