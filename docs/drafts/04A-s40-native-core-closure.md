# S40 actual current CX Core/runtime self-bootstrap closure boundary

Full Native Strict self-bootstrap is a production-source requirement,
not a representative program or mere native object witness. The exact
current CX package declares C++29 preview, modules, reflection/contracts
and proposals P2688R7/P2841R7/P2996R13/P3097R3, nine actual workspace
dependencies including cxabi/cxrt/test/IPC/API/analyzer, and concrete
platform link inputs (sqlite3, archive, yaml, pthread, Linux crypto).
cxrt and cxabi are real production static packages, not interchangeable
with the preceding minimal SDK's bounded runtime primitives.

Actual production cx.hpp exposes nlohmann::json, std::filesystem,
vector<string>, map/set and error exceptions throughout the CLI.
The actual first declared translation unit msvc_artifacts.cpp goes
through msvc_artifacts.hpp, msvc_backend.hpp and cx.hpp. Vendored
nlohmann/json.hpp is an actual implementation requiring the C++ library;
using the S37 bounded arena as a drop-in replacement would silently
change its existing model, capacity and API behavior. Actual cxrt.cpp
includes cxrt.hpp, production generic Core Result and Bounded:
std::expected, array/span/string_view and generic concepts/ranges;
it additionally uses atomic/thread/vector, cgroup/OS FFI and explicitly
categorized unsafe operations. The current concrete Native scalar
Result/collections and bounded system primitives do not establish this
entire generic/OS/resource contract. Replacing them with selected scalar
stubs, allowing arbitrary unknown bodies, or using host libraries
without Native closure proof would not constitute self-bootstrap.

The scoped independent actual gate runs the exact current selected CXC
against two unmodified real production sources (the first declared CX
TU and cxrt.cpp), C++29 Strict, genuine physical
SDK, authored include roots and actual vendored include root. No
ambient standard include paths or alternate translator/compiler/linker.
It observes real refusals, keeps actual diagnostics, requires no
accepted typed facts or usable object, and never attempts link/target
execution after failure. A separate full selected-workspace attempt is
required and neither this scoped gate nor its return code declares
self-bootstrap accepted. The direct probes do not replicate all
manifest language/graph options, and serve only to localize actual
production-source blockers beyond the canonical graph-level attempt.

The small lexical source frontier inventories literal includes from
specific actual production and vendored headers against actual base SDK
files. Conditional/macro/include reachability is not inferred: these
are direct source spelling/physical availability observations, not a
complete preprocessor dependency graph. Closing one missing include
does not prove all subsequent C++ generic types, cross-TU ownership,
library calls or machine/resource/runtime behavior.

The sibling CXC real driver includes dev/cxc_platform.h:
its first <cerrno> requirement is not dead scaffolding. Actual
Redirect::replace retries dup2 only for errno==EINTR, then performs
real stream flush and descriptor restore/close. The existing S35
bounded task-local filesystem/process API does not implement this
general descriptor/capture ownership contract. A header that only
defines an errno constant or returns a fake success would not close
that actual requirement; even an errno implementation would leave
the subsequent standard stream, string, vector and POSIX dependencies.
CXC actual whole-source and driver observations belong to the
separate producer gate.

Actual baseline direct production-source closure gates collected
two real Native Strict compile attempts and zero links/target runs.
The initial observer typo after reducing three planned probes to two
did not launch a compile; corrected runner observed the first actual
attempt, then diagnostic observer was corrected to use the genuine
structured source point (the actual compiler did not print the
missing-header spelling). Completion resumed that exact raw action
receipt rather than recompiling its source, and compiled only cxrt.

Actual first declared src/msvc_artifacts.cpp rc1 in 0.182265191 s:
preprocessor error "include file not found" at vendored actual
third_party/include/nlohmann/json.hpp:21:2 (written <algorithm>).
Actual src/runtime/cxrt.cpp rc1 in 0.246097539 s:
same error at support/cx/core/result.hpp:3:2 (written <array>).
Both actual source points bound by structured diagnostic facts;
no object, no accepted typed facts, no link, no target. Completion
runner 0.501268178 s outer, 0.418782402 s inner including prior
receipt validation but not repeating the first actual compile.
Aggregate actual observed compile2/link0/target0 across the two
separate physical actions. The source inventory inspected 12
specified real files, 1119937 source bytes and 288 literal include
occurrences, not actual preprocessor traversal. Exact manifest
621 declared real paths and 9 dependencies; genuine base SDK
headers 8 (climits,cstddef,cstdint,cstring,limits.h,stddef.h,
stdint.h,string.h). Actual CXC first own production compiler
entry also blocked, on dev/cxc_platform.h:3:2 written <cerrno>
as separately measured by lane1. Nothing here accepts S40.

The existing authored CXC cxlib source tree contains real
algorithm, array, cerrno, expected, string, vector, filesystem,
iostream and other components, distinct from the selected
eight-header SDK. Next dependency work must validate actual
freestanding header/runtime selection and semantic compilation,
not copy broad headers blindly. For instance, actual
sdk/libstdcxx/cxlib/cerrno maps to the real
sdk/runtime/errno.cpp thread-local runtime and explicit error
mapping, but selection and use require actual Native TLS/object
and link validation. The actual descriptor dependency increment
uses shared trusted Linux kernel operations and is separately
tested; this does not close the subsequent full C++ library,
runtime ABI, interprocedural and complete production graph.


Reproduce:
    python3 tests/s40_native_core_closure_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
