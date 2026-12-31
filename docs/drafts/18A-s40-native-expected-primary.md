# S40 CP49 proposal — explicit actual nonvoid expected dependency

**Isolated source/tests; not yet applied or measured.**

Actual CP48 original cxrt reached void_storage<E> (selected
native_expected.hpp:16:1). Actual cxrt.hpp DispatchResult is
std::expected<U64,DispatchError>, and actual runtime cxrt.cpp,
dispatch_execution.hpp and cxabi.cpp use only that nonvoid specialization.
Void specialization remains required by real broader product APIs, e.g.
src/cps_pkgconfig_import.cpp requirements/link_flags, src/catalog_http_local.cpp
route registration and support/cx/http/router_impl.cpp Router::add.
Those ordinary public Result<void> users continue to use <expected>;
their runtime types are not proved by this scoped change.

New owned native_expected_primary.hpp contains the exact unchanged
alternative/storage dependencies, unexpected/deduction guide and
nonvoid primary class. It also genuinely forward declares the
expected<void,E> partial specialization, preventing a primary-only
consumer from accidentally instantiating a nonvoid primary for void.
The existing native_expected.hpp remains the full public header,
including the primary and the actual unchanged void_storage and
expected<void,E> bodies. Selected <expected> wrapper unchanged.
Actual cxrt.hpp uses only the explicit existing CXC Native Linux
x64 freestanding macro route to include the owned primary; existing
Hosted maintenance consumers use standard <expected>. No include
availability test, retry or silent Native fallback; unsupported
free-standing profiles refuse.

Two actual ordinary consumer TUs: primary-only actual cxrt header
uses DispatchResult default/value/error, full U64 payload, type identity
and real ordinary C++ reference calls; public consumer includes cxrt
then public <expected>, verifies same actual primary and completes
void specialization with real default/error/copy/assignment transitions.
Actual cross-TU reference receiver and internal Native link/run42.
Primary-only dependency receipt must exclude public expected wrapper
and umbrella/void body; public consumer must contain primary, real
umbrella and wrapper. Negative primary-only void object must be
incomplete and publish no object. No expected runtime Strict proof,
void ownership proof or general ABI claim. The held original causal
Strict probe can only establish its actual next frontier after genuine
ordinary semantic pass and matching selected install (+1 owned header).


## Actual CP49 direct ordinary gate — passed

Raw `/evidence/S40/receipts/native-expected-primary-direct`.
Actual retained final CP48 selected compiler, changed source-owned header
closure. First five actual actions: primary-only compile1.720746166 s,
public-after-primary compile1.600963157 s, actual internal link
1.721181447 s, target42 0.051997494 s, primary-only void incomplete
rc1 2.001649679 s. Actual 2490745 trace bytes.
The actual primary-only dependency closure 21291 B/
22 identities/67 probes contains
the true primary/alternative/storage and cxrt headers, but neither
public expected wrapper nor umbrella. Physical primary object
5184 B. Actual public-after-primary closure
23464 B/24 identities/77
probes contains true primary plus actual public <expected> wrapper
and umbrella/void completion; object6296 B.

Actual ordinary cross-TU physical edges: primary_match (1 named relocations), primary_error (1 named relocations), primary_only_checks (1 named relocations).
Same actual primary specialization type at both real call boundaries,
and actual C ABI helper. Native internal link3 objects/
50 relocations, image8192 B.
Target42 with execve/exit_group only, no allocation or output. Actual
nonvoid default/value/error, full U64 and public void default/error/
copy/assignment all passed. Real negative source 5:41 variable of incomplete type.
No negative object. This confirms dependency and ordinary public
semantics only; no runtime Strict expected/void ownership or ABI
proof. Matching selected package refresh and original causal
Strict probe remain separate; no prior test repetition.


## Actual CP49 matching selected installed positive

Raw `/evidence/S40/receipts/native-expected-primary-installed`.
Actual primary-only1.658115437 s, public-after-primary1.712701904 s,
internal Native link1.574112663 s, target42 0.029842611 s. Four
actual actions, 1889866 trace bytes.
Primary installed closure 21291 B/22 identities/
134 probes, object5184 B, no wrapper or
umbrella. Public actual closure 23464 B/24 identities/
149 probes, object6296 B, actual wrapper and
umbrella dependencies retained. Three actual named cross-TU relocation
edges, internal link3 objects/50 relocations,
image8192 B; target execve/exit_group only. Real public
void completion and ordinary behavior accepted, no source overlay.
Prior incomplete specialization negative retained, not repeated.
No runtime expected Strict/void/aggregate ABI proof.
