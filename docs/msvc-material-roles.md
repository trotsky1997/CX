# MSVC configuration and material roles

The normal MSVC plan now contains an owning materialRoles object with format
cx-msvc-config-material-roles/1. Both ordinary manifest/workspace entry points
and cx backend msvc plan use the same planner. Build/check reports contain the same
view updated from their actual action execution rows and produced/reused output
lists. Deferred generator/module/Cpp2 plans expose their pending planning state;
the resolved plan is reported after those existing preparation phases complete.

Consumers can read actions, materials, configurations, dependencyEdges and
hostTools without opening project files or guessing from extensions. Each
material names its action, path, direction, roles, declaration evidence and
configuration context. Target material retains its actual ABI and owning
package metadata. Configuration identities preserve the explicit architecture,
CRT, toolset, SDK, source configuration and target profile. Separate Debug and
Release plans retain separate identities; this view does not authorize reuse
across them.

A cl/link/lib/rc/mt program is a host-build-tool. Its host identity comes from
the toolchain host and versions, while targetContext holds the target ABI that
the action builds. It is never reported as a produced target executable.
Compiler objects, PCH, named-module/header-unit IFC, compiler/program PDB,
dependency reports, DLL/import library, explicit EXP, resource and manifest
material use structured declarations. Missing declarations remain
declared-input/declared-output even when their filenames look familiar.

Input producer edges come from preceding normal actions with the same declared
normalized path. They preserve the existing order, including PCH/IFC prerequisites
and a manifest embed action consuming its link image. They do not resolve new
dependencies or introduce a second build scheduler.

Planning states are planned or declared. A produced/reused state requires the
same explicit plan identity, matching action index, kind, outputs and package in a normal execution report,
its successful completed/reused row and the corresponding output list.
Skipped/failed/unmatched actions remain not-reported-produced. This preserves
earlier observed products in a partial failure while keeping buildSuccess false.
Input presence is never claimed. An actually emitted response file is recorded
with its encoding as a reported-written host-input on the action. Actual
dependencyContext and explicit sourceLinks/Cpp2 translation metadata remain
owned by that action for IDE navigation.

An execution report carrying another configuration/CRT/architecture identity is
marked unmatched-report and does not supply observed output states. Material
roles describe one plan; there is no combined multi-configuration execution or
new artifact cache behind this interface.

For a selected native MSVC project, cx build --target windows-x64-msvc
--dry-run exposes planned materialRoles; an actual normal build/check writes
build-report.json/check-report.json in its existing identity output directory.
The explicit-input equivalents are cx backend msvc plan --from request.json and
cx backend msvc build --from request.json. Standard compile_commands.json remains the
ordinary commands array. This material view is additional owning metadata.

Generator outputs, CXC Strict precondition execution and runtime staging keep
their existing separate reports. This first view does not reinterpret them as
completed cl outputs or as proof of MSVC Strict/C++29 support. The implementation
and unit source were authored without executing a toolchain or tests.
