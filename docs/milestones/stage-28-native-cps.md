# S28 · Native CPS model, parser, selection and export

Base official milestone/0.1.0-m2-s27. Only S28 active. Native-first, strict-safe-first, efficiency-first. 28A depends on S23 and S27. Implement actual CPS model/parse/export and target/component selection against authoritative CPS specification, bounded validation, deterministic normalization, truthful supported subset. No package installation, offline consumer or native execution integration (S29), no unrelated SDK reads.

## Six distinct deliverables
- [ ] Native canonical CPS representation and parser, bounded decode, exact metadata, tests/instrumentation and draft.
- [ ] Independent actual CPS fixtures, real target/component and dependency representation, parse/export/reparse, rejects, source and draft.
- [ ] Native CX CLI and canonical serializer/exporter; real selected data, no legacy fallback, source/tests/draft.
- [ ] Strict validation and target/component selection, unsupported and malformed refusal, safe paths, no fake targets; unit/instrumentation and draft.
- [ ] Actual workload/process instrumentation, physical bytes/work/normalization reuse, no unsolicited SDK loading, actual refusal; sources and draft.
- [ ] Shared genuine dogfood build + all actual tests using previous configured cache; measure real timings/actions, retain exact evidence.

All four acceptance gates before release. No GH Actions, no manual hashes/cross review, no unrelated baseline/overoptimization. S29+ frozen.
