# S08 default Native Strict language-edition dogfood (draft)

The independent local two-source package uses the actual normal CX build/run
entry, without flags for an alternate compiler, without a standard library,
and without a third-party SDK. Each translation unit exercises scalar
`auto(owner)` / `auto{copy}` decay-copy and alias declarations in an
`if` initializer. The main TU returns 42; the separate linked object is
another independently compiled feature witness, not a claimed cross-TU call.
The C++26 and experimental C++29 runs additionally select the signed overload
in an auxiliary TU containing a C++26 deleted-function reason on its unsigned
overload. This is a scoped language subset, not full edition conformance.

The fixture changes the real same-path manifest and source, proving C++23,
C++26 and experimental C++29 via each actual compiler invocation's single
`-std=c++NN` argument and each published Native Strict report's actual
numeric `cxxEdition`. It requires current `native-language-edition-scope-v1`,
mode 1, accepted proof, positive measured editionFeatureChecks, mandatory
prior proof counters and complete source/runtime/constant-only coverage facts,
and zero errors or unsafe claims. Two distinct real ELF objects are linked
with CXC's internal native linker; no external frontend/linker is accepted.

Same-path negative cases require actual source diagnostics:
- selecting the C++26 deleted-function reason source under C++23 fails as
  an edition error, not a different compiler's compatibility warning;
- an uninitialized scalar read through `auto(owner)` must be rejected by
  Native Strict at actual source line 4;
- use of an alias outside the selection statement's lexical scope is an
  ordinary frontend error at 4:12, `undeclared function name`, not a
  fabricated safety report;
- calling the deleted unsigned overload is an ordinary frontend semantic
  rejection, including the producer's real deletion reason.

Each failed update must leave no rejected object or accepted sidecar,
no internal link, and no stale executable invocation. The manifest or
source is restored after each negative and actually rebuilt, linked and
run with exit 42. The same process-tree receipts record actual compile,
internal-link and program invocation counts. Monotonic elapsed time covers
the full fixture including tracing, rejected builds and restorations; it is
not an isolated benchmark or a claimed optimization. Pure harness units
check edition/proof/call trace/diagnostic guards; synthetic receipts are not
actual compilation evidence.

Reproduce:
    python3 tests/s08_native_language_editions_unit.py
    python3 tests/s08_native_language_editions_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual final independent default Native Strict workflow passed (runner
exit 0). Actual single `-std=c++23`, `-std=c++26`, and
`-std=c++29` arguments matched each published per-TU numeric policy;
all builds produced two independent Native ELF objects, linked internally,
and the application ran with exit 42. The actual `editionFeatureChecks`
counts in a.cpp/main.cpp were 3/3 in C++23, 4/3 in C++26, and 4/3 in
experimental C++29; accepted source-function coverage and zero unsafe/errors
were recorded in every report. This establishes the scoped features and
edition routing, not complete language-edition conformance.

Four genuine same-path rejections were observed:
- C++26 deleted reason syntax in C++23 at a.cpp:2:34:
  `a deleted function reason requires C++26`;
- uninitialized decay-copy at a.cpp:4:17 CXN1003 in C++29;
- escaped alias scope at a.cpp:4:12: `undeclared function name`;
- selected deleted unsigned overload at a.cpp:5:12:
  `use of a deleted function: choose signed input`.

Each had no rejected object or accepted sidecar, no internal link, and
no stale program execution; every restoration rebuilt, linked and
actually returned 42. Ordinary edition/name/deleted-function semantic
failures are not fabricated Strict reports. The first dogfood run reached
the genuine alias-scope rejection but the harness initially expected a
different diagnostic spelling. The exact source-column/message correction
and wrong-message/column controls passed 4/4 targeted harness units; the
same already-built production artifact then passed the complete workflow.

Actual traced process counts: 24 Native compile invocations, eight internal
link invocations and seven app invocations. Runner elapsedSeconds was
5.830813380 seconds for the full traced multi-edition workflow, including
negative compilation and recovery, not an independent performance baseline
or a claimed speedup.

Earlier S01–S07 source inputs and historical
contracts are unchanged. Their current consumer expectations require the
sole updated scope, numeric edition 26 from their manifest, actual edition
feature and source-function coverage counters, and no old-profile fallback.
No later-stage loops, ownership containers, reflection or full Strict
conformance are claimed (`fullStrict=false`).

Primary WG21 references:
- https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2021/p0849r8.html
- https://open-std.org/JTC1/SC22/WG21/docs/papers/2021/p2360r0.html
- https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2024/p2573r2.html
