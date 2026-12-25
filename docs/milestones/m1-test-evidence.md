# M1 historical test evidence (partial recovery)

The original first 32 lines of this file were not included in the available persistent patch set. The following context and subsequent historical entries are recovered from the original diffs. They record prior executions, not new test runs after the cloud reset.

b/docs/milestones/m1-test-evidence.md
The seven native packages Core Text/Numeric/IO, IPC Frame, CXLINT, CXFMT, Logging currently have test sources, but the M1 seed rejects the current manifest contracts before testing. Re-run with the new CX after its link; distinguish configuration, compilation, actual test result, and platform blocker.

The current new host build, named-module diamond, CXC native driver optional facts, CXC+CXLINT joint test, actual new CX dogfooding and expanded native packages, CXC hosted/native full suites, Windows, Lean-dependent proofs and GPU remain separate acceptance gates. Do not label the whole suite passed from the bounded results above. No new line/branch coverage measurement has been produced.

## Actual new host CLI, 02:46 SGT

The current host projection linked after adding the five missing product source files. Its initial actual builds exposed dangling JSON iteration in native module interface and conditional feature metadata on the GNU host; the focused policy test passed on GNU++23 and seed CX, and the repaired host linked again.

- `python3 tests/native_module_link_order_cli.py --cx <new-host-cx>`: **3 tests PASS**. Real named modules diamond links archive consumers before providers and rejects explicit mismatch; a real user app has conditional feature positive compile/run and disabled compile rejection; a named native test root lists, actually executes a passing case and reports the failing executable.
- CX native test declarations now reach the actual test runner; existing workspace registry-runner tests and full new CX self-build remain open. These results are not seven real workspace packages, CXC full-driver, or release acceptance.

## CXC native driver / CXLINT joint result, 02:47 SGT

After removing the four duplicate native lexical analysis helper objects in the actual Make source set, the full GNU++23 native CXC driver linked. `dev/tests/native_engine_source_set.py` passed, and `dev/tests/editor_facts_driver_cli.py --compiler <new-cxc> --directory <test-dir>` passed on actual native CXC. `python3 tests/cxlint_cxc_optional_cli.py --cxc <new-cxc> --cxlint <built-cxlint>` passed on the real consumer: two exact `value` ranges, no false positives for engaged/foreign, declaration-only fixture. Full standard library header and flow-sensitive paths remain untested.

The real new CX also ran `cx test -p cx-native-core-text-tests` with the documented string-name macro form: 11 passed, 0 failed, 0 skipped (actual native cx-test registry, core/test module libraries and executable linked).

Further actual new CX registry execution: `cx-native-logging-tests` 6 passed, 0 failed, 0 skipped (structured delivery, ownership/overlay/scope, redaction, sink failure); `cx-native-core-io-tests` 6 passed, 0 failed, 0 skipped (memory streams, owned line stream and transfer partial I/O/fault recovery). Other targets remain open until their actual results.

Actual new CX registry: IPC frames/request state 8 passed, CXLINT 4 passed including no edit on nested argument and valid standalone edit preserving whitespace. The generated-header test additionally observed actual __has_include absent→created→removed, compiled/cached 2/0→1/1→0/2, execution 17→31→17. No performance threshold claimed.

## Registry package acceptance, 02:52 SGT

The seven previously blocked packages actually compiled, linked and ran with the new CX and real preview CXC SDK: Core Text 11, Core Numeric 4, Core IO 6, IPC Frame 8, CXLINT 4, CXFMT 5, Logging 6. Total 44 passed, 0 failed, 0 skipped. These are seven scope-specific registry packages, not the whole roadmap, not line/branch coverage. The Cpp2 formatting fixture uses irregular supported declaration syntax and checks exact output, replay and idempotence; the implementation continues to preserve opaque statements.

Actual self-build of the new CX from the current recovery workspace is in progress.

GPT-6.2 Astra independent lanes (02:55 SGT): native Strict driver compile-facts regression 2/2 passed with CPU-only facts (literal covered-no-findings and unsupported pointer provenance, invalid output path rejected; no executed UB). Native __has_builtin positive/negative actual driver test passed. Genuine SDK optional header remains blocked at if ! consteval, not counted as coverage. Real new CX CPS build CLI 4/4 passed after correcting Git/CPS schema discriminators: ordinary plan, missing library rejection, actual C++ header consumer build/check/run, configuration lock conflict.

Actual Astra 24B: standalone EditorConfig CLI passed; after canonical fixture and variadic positional parsing fix, new host CX + actual built cxfmt passed all 18 cxfmt_cli.py tests (0 failure/skip), including multiple files with interleaved --edits and transaction/no-write behavior. Actual host GCC14 C++23 -Werror default HTTP chunk trailer regression also passed; full CXC module self-build remains open.

Further Astra scoped tests: real host native_capnp_cli.py 1/1 passed in a fresh temporary user project (actual header/module generation and MSVC preparation plan, not Windows execution). protocol_ipc_cli.py actual stdio TSP initialize/getSnapshot/shutdown and three transport-rejection cases passed; Unix socket client creation denied EPERM in the environment, IPC session remains unverified.

Actual Astra 09A/B xmake scores migration fixture: 3 real CX migrate xmake invocations, 7 assertions passed (metadata, closure, diamond order, included target provenance, scoped option, Debug/Release generated header, empty include directory). No upstream xmake/native compilation claimed.

Actual Colab Tesla T4 sm_75 device unit: local CXC recovery snapshot compiled and linked successfully; executable ran and returned 1 (flow round count differs from fixture; empty flow_gpu maximum_rounds must be greater than zero). GPU runtime disconnected/deleted immediately after observation (Reconnect visible). Device acceptance remains open.

Actual Astra 01B catalog_local_publication_cli.py 3/3 passed with new host CX, real local publication/move/selection/offline query, observation-only collection and reused snapshot protection. Scope excludes upstream network inventory.

Actual Astra catalog_flow_cli.py corrected isolated fixture 7/7 passed on new host CLI: native cx-index/1 input, typed candidate array, adapter identity, no consumption/network fetch and required error exit. Combined local catalog fixtures 10/10; not general registry coverage.

Corrected actual Tesla T4 sm_75 device unit re-run with the prior local snapshot plus the exact flow contract patch: CPU control passed, CUDA compile/link and execution printed PASS: CXC CUDA device unit. The exact patch has been applied to CXC, GPU runtime disconnected/deleted again (Reconnect visible). This is actual device-unit execution, not full heterogeneous pipeline coverage.
