# S02-r3 · Native CXCfronted structural AST + local borrow · actual joint acceptance

Date 2026-12-26 UTC+08. Exact source from newly released S01-r2, stage-specific changes only. Native-first / strict-safe-first / efficiency-first.

## Native CXCfronted product
- PA5 original structural assignment: 341/341 inputs, actual exit status and reference comparisons passed. 9 standalone actual CLI groups, 8 direct units (declarations, statements, expression structure, module syntax-only, bounds, atomic AST publication, readonly alias and strict driver).
- 48 actual translation units / 96,000 class nodes / 39,597,804 bytes under the 256 MiB test resource limit; module syntax 4096 records and seven actual rejected cases. This is syntactic AST, not semantic module provider/importer or BMI.
- Final scoped typed lexical borrow tests: 34/34 direct unit and 34/34 actual CLI; 10 valid programs yielded native ELF/linked/executed, 24 rejected did not produce output objects. Five direct or indirect escape cases accurately diagnosed CX2004; uninitialized borrow CXN1003 actual CFG; unsupported mutation, chain and temporary scopes fail closed. S01 narrow arithmetic proof remains. Final source position fix uses true kNoLocation sentinel, accepts physical source offset zero as 1:1; genuinely absent position remains 0:0. Initial real joint failure recorded and fixed; final two needed CXC TUs rebuilt, not entire source.
- Native-borrow-scope-v1 actual referenceBindings and closedAliasReads counters; fullStrict=false. Unsupported forms are not certified.

## Efficiency-first actual work and resource contract
- Independent actual structural trace: 2048 ordered precedence subtrees, 16,402 tokens, peak window 4096, 2054 checkpoints, 2049 rewinds, expression peak nesting 4 and arena 2 MiB. Actual 64 nested parentheses passes (peak nesting 130); 16384 input rejected under 2 MiB child stack, no abnormal signal or usable output. Fresh and preserved AST resource failure transactions, precise include/#line positions and goto structurally accepted but Native Strict denied. Final Thinkbook WSL independent strace: eight actual compiler invocations, no foreign executables. This is actual measured scoped workload, not arbitrary benchmark or unrelated baseline.
- Actual production CX required 68 scheduled Ninja steps, all compiled and linked. Reused unchanged configured source objects from S01 build; no repeated full build. These are maintainer build facts, not a claim of complete product TU-incremental engine (belongs to revised S14).

## Actual joint pure CX
Final same source-built CX and final source-built location-fixed CXC, all three independent actual runners exit 0.
- Canonical default offline build/run through native-borrow-scope-v1, executable returns 42. Real mode1, unsafe/errors zero; actual precise JSON diagnostics CXN1003 1:30, CXN0001 1:1, CX2004 4:12, structured facts match canonical diagnostic. Actual legacy scalar SDK and distinct Hosted SDK rejected before compile/link; no downgrade.
- Independent two-TU local borrow project: two actual Native ELF objects/internal link, returns42. Both per-object reports referenceBindings=1/closedAliasReads=1/errors=0/unsafe=0. Three same-path source edits exact local-escape a.cpp:5:12 CX2004, alias-escape 6:12 CX2004, mutable-owner 5:5 CXN0001 rejected; actual no rejected object/accepted sidecar/new link or stale execution. Each restoration runs42 again. No claim of full external cross-TU strict call support.
- Runner unit 3/3 new, inherited 6/6. Actual CLI report consumer unit reads real Native accepted/rejected JSONL and preserves diagnostics. Final actual CXC audit is above. Matching source/test/draft paths: CX tests/native_cxc_default_strict_cli.py, tests/s02_native_local_borrow_cli.py, tests/s02_native_local_borrow_unit.py, docs/drafts/01A-s02-r3-local-borrow-dogfood.md; CXC dev/tests/native_strict_scope_cli.py, native_strict_scope_unit.cpp, native_s02_r3_ast_boundary_trace_cli.py with CXC stage docs/drafts.

All S02 scoped functionality, safety/efficiency/performance source, unit/instrumentation source, documentation draft and actual compilation/run accepted. S03 and beyond not yet accepted. No GitHub Actions workflow, no unrelated baseline, compatibility shim or Hosted substitution.

