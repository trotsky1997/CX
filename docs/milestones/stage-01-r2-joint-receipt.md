# S01-r2 · Native-first / strict-safe-first joint actual acceptance

Date: 2026-12-26 (UTC+08). Both repos evaluated exact independently prepared S01-r2 source trees (old S01 source plus current-stage changes only). Hosted bootstrap tools are not product frontend acceptance.

## Actual CXCfronted evidence
- PA1–4, originals unmodified: 67/67 + 42/42 + 21/21 + 125/125 = 255/255.
- Native-only dependency scanning, physical include lookup, raw macro-header tests: 3 groups passed; native real dependency selection and output alias protection.
- Native Strict typed unit 17/17, independent CLI 17/17: 5 positive actual ELF objects and native internal links/executions; 12 negative cases rejected, no object. True initializer/branch rule CXN1003; unknown, unsafe unsequenced, unproved arithmetic CXN0001. Safe constant int addition (41+1 real exit 42 and INT_MAX+0 boundary) proven, no generic numeric claim.
- Actual selected headers/source reflected in depfiles; failed compilation preserved old artifact and did not create a new object. Real resource/transaction test used 256 macros, 2336 PP tokens, 512 conditional depth, 200 include depth accepted, 201 rejected; 6 fresh/preserved transaction controls passed. Cloud ptrace unavailable, final Thinkbook WSL strace actually observed 11 CXC calls, no foreign frontend or linker execution.

## Actual CX and joint dogfood
- Source-built CX configured exact S01 tree; 384 necessary Ninja actions compiled/linked successfully, existing unchanged objects reused; one shared binary.
- CX public default offline build/run with actual final CXCfronted generated ELF, native internal link, program returned 42. Initialization and unsupported aggregate controls refused; real Hosted SDK and legacy flags rejected; no full Strict silent fallback; no external front end.
- Final independent dogfood runner exit 0 (test source corrected to read published per-object Strict JSONL, not temporary request records; runner unit 6/6). Default offline two-source project yielded two Native objects and internal link, real run 42. Each real object had native-scalar-scope-v1 persisted report (1 and 2 checked functions, unsafe/errors 0). The second TU really links; no claim of external cross-TU strict call support. 
- Same source path negative updates refused: a.cpp:5:12 CXN1003 (uninitialized); a.cpp:3:1 CXN0001 (unsupported). Both had no rejected object, no accepted sidecar, no link and no stale executable run. Restored input rebuilt and executed 42 twice. This was performed on identical source-built CX and final CXC with the completed runner.
- Tests: CX tests/native_cxc_default_strict_cli.py, tests/s01_native_first_dogfood_cli.py, tests/s01_native_first_dogfood_unit.py; CXC dev/tests/native_strict_scope_unit.cpp, dev/tests/native_strict_scope_cli.py, dev/tests/native_strict_driver_gate_cli.py, dev/tests/native_s01_r2_pipeline_trace_cli.py. Source and draft references documented on each stage PR.

Status: four requirements met for this *narrow S01 scope* (function and security/performance scope, unit/instrumentation sources, documentation draft, real runs). Next stage S02 not claimed. No complete C++/Strict/SDK claim, no backward compatibility promise, no GitHub Actions workflow used.

