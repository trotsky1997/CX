# S28 · Native CPS model, parser, selection and export

Base official milestone/0.1.0-m2-s27. S28 four scoped gates actually passed. Native-first, strict-safe-first, efficiency-first. 28A depends on S23 and S27. Implement actual CPS model/parse/export and target/component selection against authoritative CPS specification, bounded validation, deterministic normalization, truthful supported subset. No package installation, offline consumer or native execution integration (S29), no unrelated SDK reads.

## Six distinct deliverables
- [x] Native canonical CPS representation and parser, bounded decode, exact metadata, tests/instrumentation and draft.
- [x] Independent actual CPS fixtures, real target/component and dependency representation, parse/export/reparse, rejects, source and draft.
- [x] Native CX CLI and canonical serializer/exporter; real selected data, no legacy fallback, source/tests/draft.
- [x] Strict validation and target/component selection, unsupported and malformed refusal, safe paths, no fake targets; unit/instrumentation and draft.
- [x] Actual workload/process instrumentation, physical bytes/work/normalization reuse, no unsolicited SDK loading, actual refusal; sources and draft.
- [x] Shared genuine dogfood build + all actual tests using previous configured cache; measure real timings/actions, retain exact evidence.

All four acceptance gates before release. No GH Actions, no manual hashes/cross review, no unrelated baseline/overoptimization. S29+ frozen.

Actual scoped acceptance: [joint actual receipt](stage-28-native-cps-joint-receipt.md).
