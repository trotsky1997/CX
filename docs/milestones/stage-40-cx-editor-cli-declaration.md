# S40 CP39: narrow editor CLI declaration role

Actual matching CP38 original CX main crossed the previous ranges blocker at
the API service header; it next stopped at editor_semantic_delta.hpp:6:2
<deque>, via editor_protocol.hpp:4/main.cpp:22. Actual 4.320326729 s, rc1,
no object/link/target. Raw /evidence/S40/receipts/cx-entry-selected-g1-cp38-api-declaration.

Actual semantic cache is an owning FIFO with URI erase, bounded integer and
result budgets, ordered lookup, ID stability, clear and append; the previous
append-only declaration role cannot implement those semantics. The main
translation unit, however, has no semantic cache/session/wire owner. Its
sole editor calls are command(options) twice (TSP and protocol) and
cxlsp(options) once. It includes complete editor_protocol.hpp and
editor_cxtsp.hpp redundantly; it does not call cxtsp directly.

Move exactly the two actual declarations to one narrow editor_cli.hpp with
the existing Options forward declaration. Main includes this header instead
of the two complete ones; complete protocol includes it, retaining true
additional overload cxlsp(Options,LspTools). Actual definitions in
editor_command.cpp and editor_cxlsp.cpp stay byte-identical. Complete
protocol/CXTSP header owners other than main remain unchanged. No runtime
stub, stream/queue facade, callback suppression, copy or alias. Actual
SemanticDeltaCache FIFO/eviction/URI erase/budget/ID behavior remains
byte-identical; no claim that the actual editor service TUs are admitted
under that Native scope.

The source-boundary test checks exact product preimages, actual three call
sites, narrow declaration scope and actual unmodified definitions and
semantic cache files, plus the actual prior/remaining full include owners.
It records source byte extents and zero compiler/link/target actions, not
runtime proof. Lane6 coordinates one causal original CX main attempt on
matching selected CXC and if needed one targeted maintenance main
compilation; no duplicate existing semantic cache or service tests, no
full product build. Actual source boundary and original main observations below.

## Actual CP39 source boundary and original main

Raw /evidence/S40/receipts/editor-cli-declaration-boundary/observation.json: 1018 actual source
files scanned; 72 direct complete protocol owners and nine CXTSP owners
remain, five actual definitions/cache paths byte-identical, exact three
main call sites unchanged. Source-check compiler/link/target actions zero.
Actual main 108190 -> 108157B, protocol 3317 -> 3287B, new narrow317B.

The separate one actual original main matching selected CXC compile crossed
prior deque and stopped at support/cx/logging/event.hpp:4:2 <chrono>, via
logger/file_sink/logging_config to main.cpp:24. Actual 4.517704320 s, rc1,
no object, link or target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp39-editor-cli-declaration.
No claim of a full Native product or self-bootstrap generation.
