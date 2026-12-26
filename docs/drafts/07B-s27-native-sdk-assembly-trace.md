# 07B S27 independent Native SDK assembly and selection trace

Scope: one actually supported Linux x64 Native SDK installation,
native-minimal selecting core, or native-modular containing core and the
optional modules component. This is a closed supported SDK distribution,
not a claim of full freestanding/hosted standard-library conformance,
other architectures, external delivery or CPS packaging.

The independent executable fixture is
tests/cx_s27_native_sdk_assembly_trace_cli.py. It uses the actual current
Native CXC and installer to create two distinct task-owned roots. Physical
file inventory records the real driver, descriptor, eight headers,
and indexed actual runtime archive (memory/string object members), and only
the requested modular installation adds the actual C++23 cx.sdk BMI and ELF
object. The genuine typed export records are read independently from binary
BMI and matched to the global defined object symbols cx_sdk_min and
cx_sdk_max. No provider is synthesized as a placeholder and no protected
unrelated SDK content is scanned.

Actual selected discovery is observed from the installed driver: core
minimal, core-only request against the modular profile, and explicit
modules selection against the modular profile. The component work report,
actual file operations and bytes demonstrate that the unrequested module
payload is not opened by core-only inspection or core compile/link, while
the selected module has actual validated bytes and two records. Each
installed core compiles a real header/runtime program using actual memcpy
family and strcmp behavior, internally links the two needed real archive
members and executes 42. The optional module is imported using the installed
BMI, not a freshly authored provider source; two actual imported call
relocations match its separate actual provider object, and the internal
link executes 42. The ordinary importer explicitly has unproved body
safety and no transferable Strict claim.

The CX public selector and actual independently authored project consumers
use the installed product. Default core against a modular root must not
probe the optional module payload; ordinary module selection requires an
explicit component request, reads the true installed BMI/object and never
rebuilds an SDK provider. Default Strict module consumption must reject
rather than infer proof from the ordinary BMI. Installer refuses unsupported
target, unknown requested component and an existing root without publishing
a different or partial SDK.

The real per-PID strace audit records actual installer/Native compiler/
internal-link/target processes, physical file operations, producer work and
monotonic elapsed. The requested profiles are different legitimate products;
this is explicitly not a performance baseline comparison. No hand-verified
digests, foreign compiler/tool fallback, network or untrusted package
execution. Actual final measured results will be appended after the sole
shared production build and isolated actual installation/consumption gates.

Primary standards references: working draft [compliance]
(https://eel.is/c++draft/compliance) and [module.import]
(https://eel.is/c++draft/module.import); WG21 P1689R5
(https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2022/p1689r5.html)
describes actual build dependency and compiled-module-path concepts.
The CXC-native bounded component schema is a product-specific artifact
contract, not general module format interoperability.

