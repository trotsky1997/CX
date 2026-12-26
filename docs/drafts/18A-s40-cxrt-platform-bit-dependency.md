# S40 CP22 — actual Linux cxrt platform-only header scope

The actual original Linux cxrt action crossed the frame-owned dispatch
counter dependency and refused at `src/runtime/cxrt.cpp:6:2 <bit>`.
The precise only call using this header is the existing Windows
`std::popcount(process)` affinity mask computation inside the
`_WIN32` branch. The existing Linux path instead computes affinity
with `CPU_COUNT(&affinity)`; it has no use of std::popcount
or other bit facilities.

The sole product edit moves the original unmodified `#include <bit>`
into the existing `_WIN32` include branch above windows.h.
Windows retains the exact dependency and original computation;
Linux no longer asks the compiler for an unused header. No
library algorithm/API changed, no new selected SDK wrapper,
and no synthetic platform types or host fallback. Windows behavior
is preserved by source edit only; no Windows execution is claimed.

Use the existing actual required source instrumentation
`tests/s40_native_cxrt_frontier_cli.py` once against the exact
latest coherent CP21 compiler and the actual retained canonical
Linux-x64 native-dev Strict source action. This is the relevant
real compilation verification of a dependency-routing change:
observe whether actual original compilation crosses <bit>, preserve
raw structured diagnostics and failclosed no object if another
dependency remains. No redundant positive toy or artificial
Windows fixture, no independent CXC build or repeated original
source probe. Actual measured result pending. S40 G1 only.

## Actual original Linux source probe (CP22)

The genuine original required cxrt action with the latest coherent
`installed-g1-cp21-assert-stack-record-runtime-coherent/bin/cxc`
and exact retained canonical source identity/flags crossed the
unused Linux <bit> dependency. Actual compiler rc1 at the next
real blocker `src/runtime/cxrt.cpp:8:2 <thread>`, actual compile
**2.345383332 s**, outer **2.474290372 s**; no accepted object,
link or target. Exact raw
`/evidence/S40/receipts/cxrt-selected-platform-bit-frontier/`
and sibling observation/trace receipts. A single actual source
dependency verification was performed; no synthetic fixture,
repeated previous gate, independent producer or Windows test.
The selected Linux dependency route advanced only; no successful
Native Strict self-bootstrap generation is established.
