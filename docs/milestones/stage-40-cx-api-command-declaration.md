# S40 CP38: private dependency of actual API service CLI dispatch

Actual matching CP37 original main crossed <variant> and stopped at
support/cx/core/bounded.hpp:18:2 <ranges>, via main.cpp:22, Native actual
3.779497979 s, rc1, no object/link/target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp37-destination.

Actual main includes native_api.hpp already, then includes complete
native_api_service.hpp only for its sole api_service_command(options) call.
The latter pulls native_api_worker_inputs.hpp, cx/api/worker_plan.hpp,
runner.hpp, app.hpp, http/problem.hpp, core/prelude.hpp, bounded.hpp and
ranges. Main neither names nor requires NativeApiService, WorkerPlan,
RunnerRequest, HTTP problem/range adapters, or bounded range operations.

Move exactly one actual api_service_command(const Options&) declaration
from the complete service header into the existing narrow native_api.hpp;
remove the now redundant full-service include from main.cpp. No wrapper,
duplicate definition, new callback, stub or behavior change. Complete
service users native_api_service.cpp, native_api.cpp, runner.cpp and
msvc_command.cpp retain their existing complete dependency, actual
implementation in native_api_service.cpp still dispatches to the same
service route. The additional callback overload remains in its actual
owning header. No change to real bounded try_at/slice, borrowed_range
lifetime guard, HTTP adaptation, worker launch, service safety or selected
SDK. No claim that those actual service implementation TUs are now Native
admissible.

A focused source-boundary test verifies exact immediately preceding source
preimages for the three changed product paths, retained actual call and
definition, direct complete-type owners and the observed former chain.
It reports source byte extents without compiler/link/target work, not actual
runtime success. Coordinate one causal original CX main compile with
matching selected CXC. If needed, one targeted actual current maintenance
main owning TU compile with configured flags/no forced PCH; no duplicate
existing service test or whole product rebuild. Actual source boundary and original main causal observations below.

## Actual CP38 source boundary and original main

Raw /evidence/S40/receipts/api-command-declaration-boundary/observation.json: source boundary passed, three changed actual
source paths, eight observed former causal includes and four actual complete
header owners preserved. The main call and actual same dispatch definition
are unchanged; bounded ranges are outside this change. Zero compiler/link/
target invocations in the source check. Actual source extents:
- src/main.cpp: 108224 -> 108190 bytes.
- src/native_api_service.hpp: 2727 -> 2686 bytes.
- src/native_api.hpp: 1079 -> 1219 bytes.

The separate one actual original CX main compile on matching selected CXC
crossed the previous <ranges> blocker and reached editor_semantic_delta.hpp:6:2
<deque>, via editor_protocol.hpp:4 and main.cpp:22. Actual 4.320326729 s, rc1,
no object/link/target. Raw /evidence/S40/receipts/cx-entry-selected-g1-cp38-api-declaration.
No claim of executing the unchanged API runtime or a completed Native CX
self-bootstrap generation.
