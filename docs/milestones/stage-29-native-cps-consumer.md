# S29 actual Native consumption of managed CPS installation

The supported installed dependency is an explicitly declared managed
Linux x86-64 CPS 0.15 interface/static C ABI archive and explicit include
file set. The project manifest uses
`[dependencies] name={cps="Package",descriptor="../installed/.../Package.cps",components=["api"],configuration="Release"}`.
The actual selected package is an immutable-in-the-current-invocation
material leaf, not a source package pretending to be compiled. CPS
internal component dependencies are resolved from the actual installed
projected base descriptor; external CPS package requirements, ambient
search, raw compile/link flags, arbitrary runtime/tool/plugin/module
material and custom unproved ABI requirements are unavailable in this
scope. The canonical model and installation profile is reused rather
than interpreting a second set of material capabilities. A declared
BMi/module name cannot stand in for actual CXC compiler-owned module
proof; S29 does not admit it.

The actual installer receipt is a bounded exact-shape declaration of
selected package/version/target, component/configuration and material
paths, not a proof of file contents or imported body safety. The
consumer re-derives selected materials from the actual local descriptor
and actual CPS resolution. Each selected header/archive must match a
receipt coordinate and kind, remain beneath the explicit physical
prefix as a regular nonlinked file, and have its actual bounded extent.
Only current selected rows are consumed, not unrelated installed
materials. A bounded archive preflight inspects actual indexed
x86-64 ELF relocatable member structure using the same installation
profile; the genuine internal linker still decodes and validates actual
selected object members and final executable, not the receipt alone.
No manually supplied checksum or proof is accepted.

Default Native Strict, grouped ownership and ordinary-module execution
do not permit these unknown installed bodies; build/run/test require
explicit offline ordinary-native. The existing Native DAG has a
selected installed-leaf readiness action with no compiler action for
the leaf. Only approved `-I` include roots and simple `-D` definitions
are projected to actual local CXC source actions, and selected archives
are ordered actual inputs to the independent Native internal linker.
Real CXC TU dependency reports must be complete/cacheable for this
scope and cannot contain an undeclared installed header. The actual
material input roots are bound to the selected local plan, with
existing workspace-local S26 output/cache trust unchanged. Changes
to actual consumed header bytes/identity or archive bytes are checked
by the existing content-based incremental execution; no stale output
executes when validation or link fails. Source-only Native DAGs do
not enter the extra CPS header proof. Link image proof must include
real non-SDK archive input and member decode work when a selected
archive exists. Final generation commit uses the existing transaction
after actual current material checks.

Public ordinary build/run reports include `nativeCps` selected-leaf
evidence, with actual absolute descriptor/prefix/include/header/archive
paths, selected coordinates and relative receipt file rows/actual byte
extents, physical archive read count, materialized true and
bodySafety unproved. This is limited material admission for an
explicit ordinary invocation, not proof of whole-language safety or
trusted arbitrary machine code. The installed dependency remains a
package-only lock identity; actual input content is revalidated
independently when consumed or reused.

The direct tests/cps_s29_native_consumer_unit.cpp tests precise argument,
link and actual dependency proof admission/role boundaries using
controlled fact records. Independent actual
tests/cps_s29_native_consumer_boundary_cli.py uses a genuine Native
source/ELF and real CXC SDK archive builder, canonical install, actual
CX lock/compile/internal link/run42 and warm reuse, default-Strict,
missing/link header, receipt target, malformed archive and actual
undeclared header dependency refusal, and recovery. Non-accepted
material is never executed or published as a current product; prior
complete generations are retained. Actual compiler/consumer receipts
await the one common S29 build.

Primary references:
* https://cps-org.github.io/cps/schema.html
* https://cps-org.github.io/cps/searching.html
* https://cps-org.github.io/cps/components.html
