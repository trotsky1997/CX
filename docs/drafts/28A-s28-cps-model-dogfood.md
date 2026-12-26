# S28 independent actual local CPS model, selection and export (draft)

Task-owned descriptors are genuine CPS 0.15 JSON documents. They do
not claim that their declared artifacts are installed. Widget 2.3.1
compat 2.0.0 has Debug/Release, selected client interface, engine
archive, link-only archive and unselected interface. Both client
and engine reference Atlas headers, so the true dependency closure
has one shared Atlas component; the link-only archive must not
contribute its private compile headers or definitions. Explicit
local Atlas 1.4.0 x86_64 and 1.5.0 aarch64 variants satisfy the
declared version/component requirement, selected by actual explicit
target metadata rather than host execution or SDK/runtime guesses.
Select Debug exact and Release compatibility, and cross-architecture
ARM model only; all file paths are model metadata. Verify actual
selected component coordinates, dependency roles, configuration
override paths, unique headers, compile definitions and link order.
No fake archive/header is created or opened.

Inspect real authored descriptors, compare preserved raw documents,
prefix reconstruction, exact physical input descriptor bytes,
structural node/depth and component/configuration/requirement work.
A separate Future descriptor includes one unrecognized type, which
must remain opaque in raw input, absent from recognized components
and unselectable. Another independent Leaf descriptor exercises a
symbolic declaration plus a header-only default component, no
artifact location. Actual import projection for Widget:engine at
Release is strictly metadata-only with no material availability.
Explicit named prefix search is local; even an actual matching
descriptor in deliberately set ambient CPS_PATH/CPS_PREFIX_PATH
cannot satisfy an undeclared local input.

Actual canonical cx interop cps export writes an independently
placed descriptor with its real CPS 0.15 content. Reparse it at
the new prefix, then resolve again to ensure identical declaration
semantics and actual relocated paths, without materializing or
consuming artifacts. Verify actual selected model work counters
and physical descriptor inputs, separate from native runtime or
package scheduling. Controlled negatives check missing explicit
dependency, unknown and ignored components, missing configuration,
version outside compatibility, target mismatch, unsupported schema,
invalid unselected usage, unsafe path, malformed required version,
dependency cycle, duplicate JSON key, and retired flat command.
Restore each amended descriptor and actually resolve again, never
overwrite the previous accepted exported document on rejection.
Audit actual CX process and local physical opens, zero external
compiler/link/target/fetch/material opens or artifacts.

Official CPS references (0.15):
- Package Schema, https://cps-org.github.io/cps/schema.html
- Package Configurations, https://cps-org.github.io/cps/configurations.html
- Package Searching / Prefix Determination,
  https://cps-org.github.io/cps/searching.html

The fixture observes the selected model surface and exact supported
contracts; it makes no all-CPS compliance, artifact availability,
installed-package consumption, toolchain execution or S29 claim.
Pure extent/trace guards are inert inputs, not actual result evidence.
Retain per-action monotonic times and actual production fields, not
a fabricated benchmark.

Actual independent final artifact passed first attempt, exit 0.
Five real descriptor inspections each read one descriptor and one
directory entry. Widget 1950 bytes/67 JSON nodes/depth7/four components/
two configuration records/one requirement; Atlas x64 1033 bytes and
ARM 1034 bytes, each 37 nodes/depth7/two components/two configuration
records; Future 411 bytes/16 nodes/depth5/two declarations/one ignored;
Leaf 488 bytes/20 nodes/depth5/two components. No resolution work
was fabricated for inspect. Actual Future raw retained the unknown
declaration while recognized model omitted it. Actual Leaf selected
symbolic feature plus headers, two component selections/two reuses,
one platform check/one reference visit, zero dependency edges.

Actual Widget Debug x64 exact, Release x64 compatible, Release ARM
explicit model and relocated Release x64 all supplied the same three
real descriptors (Widget1950/Atlas1033/1034 bytes, candidate order
tested), with actual four component selections/three reuses,
three platform checks/three reuses, five reference visits/four
dependency edges. Resolution work did not pretend to reread descriptors:
physical parse work is retained in modelInputs. Actual selected order
client, engine, Atlas:headers, linkkit; one shared Atlas node.
First three have compile/link/runtime true; linkkit compile false,
link/runtime true, and omitted private compile attributes. x64
selected Atlas1.4.0, explicit ARM model Atlas1.5.0, both matching
actual requirement1.2.0. Debug links name libwidget-debug.a then
libwidget-link.a, definitions WIDGET_CLIENT=1/WIDGET_DEBUG=1/
ATLAS_DEBUG=X64_ID. Release links name libwidget.a then libwidget-link.a,
definitions WIDGET_CLIENT=1/WIDGET_RELEASE=1 and
ATLAS_RELEASE=X64_ID or ARM_ID respectively. None of the declared
lib files was opened or materialized. Actual import engine@Release
reported archive location @prefix@/lib/libwidget.a, provenance
material available false/metadata-only. Explicit named prefix selected
one x64 Atlas component with one selection/one reuse/one platform
check/one reference visit. Canonical actual export/reparse preserved
the exact 1950-byte declaration and changed only Widget prefix-derived
resolved usage paths.

Thirteen actual refusals: explicit dependency absent despite matching
ambient path (cps-missing-package Atlas); missing no-such component and
ignored unsupported component (component-not-found); missing Unknown
configuration (configuration-not-found); requested Widget version
outside declared interval (cps-missing-package); target-incompatible
Atlas (cps-missing-package); schema not 0.15 (unsupported_schema);
malformed unselected extra definitions and unsafe extra path
(invalid_component); invalid Atlas requirement version
(invalid_package); cycle Widget:client@Debug -> Widget:engine@Debug
-> Widget:client@Debug (cps-cycle); duplicate JSON name key
(invalid_package); retired flat cps command (arguments, unknown
command: cps). All six amended descriptors restored, actual selected
model resolved again. Previously exported descriptor bytes remained
unchanged on every refusal.

Actual process audit counted 33 CX invocations, zero compiler,
native link, target execution, Internet connection or material artifact
opens/creation. Inner elapsed 2.5521465540514328 seconds, outer
2.630775728 seconds. Pure observer units2/2. No S29 material
consumption/installation claim.

Reproduce:
    python3 tests/s28_cps_model_unit.py
    python3 tests/s28_cps_model_cli.py --cx ACTUAL_CX --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
