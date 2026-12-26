# S40 CP35: source-private native runtime obligation image verifier

The genuine CP34 original CX Native main first moved past the former JSONL
stream dependency, then stopped at `src/native_runtime_obligation.hpp:5:2`
(`<fstream>`), through `native_sdk_discovery.hpp:5` and `main.cpp:2`. Actual compile
2.751550160 s, rc 1, no object, link or target. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp34-jsonl`.

The discovery, selected component inventory, manifest admission, JSON receipt
and provisional compile checks need no physical image stream. The one actual
caller of the physical image verifier is `src/build.cpp`. This change moves
its exact existing definition to `src/native_runtime_obligation_image.hpp`;
only build.cpp includes this private header. Explicit `<array>`, `<fstream>`,
`<limits>` dependencies move with their owner; the original header directly
includes `<iterator>` for its existing std::size(table).

This is a dependency cut, not a new reader or a new runtime proof. The moved
function retains the complete existing selected identity/closure checks,
ordinary prerequisite linkage and exact four five-byte E8/rel32 image reads,
the same physical path checks, field decoding and failure behavior. Existing
transaction ownership and publication semantics are untouched. No fstream
facade, host fallback, general Strict admission, new selected SDK component or
complete Native self-bootstrap is implied. The actual build-only fstream
reader remains; only an actual future build.cpp blocker warrants revisiting it.

Gate plan:
* The focused source boundary test reads canonical source and the retained
  exact immediately preceding header. It verifies byte-for-byte moved function,
  exact remaining public header, include ownership and the genuine single call,
  and records actual file count and byte extents. This is a source check only,
  with zero compiler/link/target actions.
* After immutable CP34 capture, compile the actual original CX main once
  through the same canonical selected CXC action and record the next concrete
  diagnostic or real object. If changing the owning build translation unit
  requires a product build, coordinate the unique affected actual compile and
  existing real runtime transaction gate; no independent repeated accepted
  CP34 provisional gate.
* Actual build.cpp compile/link/transaction re-execution is not claimed here.
  No performance or completion claim is inferred from fewer header dependencies.

## Actual CP35 evidence

Source-boundary test passed: 1015 actual source files scanned,
build.cpp sole private include owner, 4417-byte verifier definition exactly
identical to immutable CP34 preimage. Public header 15757 -> 11306 bytes,
private header 4582 bytes. Zero compiler, link or target invocations in this
source check. Its actual observations are retained at
/evidence/S40/receipts/runtime-image-private-source/observation.json.

The separate actual original CX main compile on matching CP34 Native CXC
crossed the earlier fstream dependency. It stopped at arguments.hpp:4:2
missing <deque>, via main.cpp:9; actual 2.920298377 s, rc1, no object, link
or target. Raw /evidence/S40/receipts/cx-entry-selected-g1-cp35-image-private.
No claim that the unchanged build-only reader was executed in this CP35 check;
no speed ratio or full Native Strict self-bootstrap result.
