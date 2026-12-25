# S09 default Native Strict typed control-flow and LowIR dogfood (draft)

The independent two-source package uses the real local CX default build/run
entry, no alternate compiler option, standard library, or third-party SDK.
Each real TU uses two bounded scalar counted loops, typed conditional
control-flow, and C++29 experimental named continue/break targeting the
outer loop. Sentinel writes after the inner loop distinguish both named
transfers from incorrectly targeting the nearest enclosing loop. Main
returns 42 only for the intended control path; the auxiliary TU is another
separately compiled witness, not a claimed cross-TU call.

The actual source mode is C++29, verified from each real Native invocation's
single `-std=c++29` option and each published Native Strict report. The current
`native-cfg-scope-v1` report must be accepted in mode 1 with zero errors and
unsafe, complete source/runtime/constant-only coverage and previous mandatory
proof facts. Each TU must show at least two actual loop proof and control
transfer checks, positive CFG edges, and actual CFG node and solver-work
counts above the function count, actual positive CFG edge-work, solver
rounds, lowered blocks and instructions, with validatedLowIR=true. Work
counts are summed over reported partitions, not inferred unique global nodes. Distinct actual Native ELF objects are
linked by CXC's internal native linker, then the actual app runs with 42.

Same-path negative cases use four precise controls:
- a potentially uninitialized local after a conditional branch merge;
- a local missing initialization when a proved counted loop can execute zero times;
- a runtime loop upper bound outside the present finite counted-loop proof;
- a named transfer with no active enclosing target (ordinary frontend
  error, not a fabricated Strict report).

Each rejection must have the corresponding actual source diagnostic and
leave no rejected object or accepted sidecar, no link, and no stale app
execution. Restore the valid source after each and actually rebuild, link
and run it with exit 42. Process-tree receipts preserve actual Native compile,
internal-link and app invocation counts and all emitted CFG proof/work
metrics. The elapsedSeconds from a monotonic clock is the whole traced
workflow including rejections/recoveries, not an isolated benchmark or
unsubstantiated optimization claim. Pure harness tests assert the contract;
synthetic receipts are not actual compiler evidence.

Reproduce:
    python3 tests/s09_native_cfg_unit.py
    python3 tests/s09_native_cfg_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending. S01–S08 source fixtures and original tested
behavior remain unchanged; their current proof consumers require the sole
S09 scope, actual CFG fields and previous mandatory proof facts. No
arbitrary looping/recursion, containers, class/ABI, or full Strict
conformance are claimed (`fullStrict=false`).

Primary language references: https://eel.is/c%2B%2Bdraft/stmt.for
and WG21 named control-transfer proposal
https://www.open-std.org/Jtc1/sc22/wg21/docs/papers/2026/p3568r4.html.
