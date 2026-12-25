# Installing observed native products as CPS packages

The normal CLI now provides:

    cx interop cps install-package --installation layout.json --artifacts build-report.json --destination selected-prefix

--force explicitly permits replacement of existing regular destination
files. The command copies declared native products, writes ordinary split
CPS files and writes a per-package owning installation manifest. It does
not compile or execute a producer or installed program. No command or test
was run while implementing this stage.

The mapping format is cx-cps-native-package-layout/1 with a nonempty packages
array. Each package specifies package, version, descriptor, description and
configurations. Each configuration maps sourceConfiguration, the exact
native report spelling, to a public CPS configuration and has explicit
artifacts entries containing node and prefix-relative destination.
tests/fixtures/cps-native-install/layout.json is a small concrete example.

The report must be a successful produced cx-build-artifacts/1 report, or a
normal build report containing that object in artifactReport.
Every bound artifact must be an observed target product of the selected
package/version and source configuration. One package cannot combine
different target identities. Static libraries, shared products, applications,
executables and tools map to ordinary CPS archive, dylib and executable
components. Source identity and observed paths stay attached to the export
documents. Interface components retain their declared public usage.

The exporter derives cps_path from the actual descriptor destination and
feeds actual per-configuration locations to the existing split CPS exporter.
Thus the installed primary/appendix files can be loaded and resolved by the
normal CPS loader rather than serving as a separate report-only format.

The delivery step prepares the whole batch before writes. It rejects
non-relative artifact/document destinations, conflicting destinations,
linked/reparse destination directories, selected source aliases and
replacement without --force. Products must be explicitly named existing
local regular files. It creates the necessary ordinary parent directories,
copies products and writes metadata. Mid-delivery I/O failures return
ok=false with completed records and the failed destination. The operation
does not promise a transaction or remove already copied files/directories.

The per-package installation manifest names its observed artifact sources
and installed destinations. The command report separately records documents
and manifests actually written. It marks materialized only after complete
successful delivery. Executed remains false because no subprocess ran.

For an observed Windows shared product the binding also requires an explicit
linkDestination. The producer's importLibrary record must name a separate
produced/reused output and the exact owning ABI. The CPS configuration then
uses location for the DLL and link_location for its import library. The
installation manifest delivers both products. There is no filename guessing
or substitution of a DLL for an import library.

debugDestinations can explicitly bind a reported debug kind to its own
destination, for example program-pdb to symbols/Front.pdb. A missing,
ambiguous or unobserved debug product is rejected. The configuration's
x_cx_debug_artifacts records relocatable paths. The file is copied as data;
the installer does not start a debugger or parse a PDB.

Each package can request runtimeStages:

    "runtimeStages": [
      {"node":"app","configuration":"Debug","destination":"bin"}
    ]

The configuration is the public CPS label; sourceConfiguration identifies
the actual completed build report. Every reachable ordinary product needs
an explicit installation binding in that configuration. The normal CPS
resolver creates usage, runtime_plan creates a candidate, and
native_component_runtime_plan selects the actual native graph closure.
stage_runtime performs the copies after product/document delivery. Host
tools do not enter the target runtime closure. Products already installed
at the exact runtime destination are recorded as providedByInstallation.
The runtime report preserves the original stage_runtime copiedFiles/files
and any error details.

After actual runtime copying, the requesting package's installed manifest
records copied runtime files as owned runtime entries. Files already
provided at the same installed path are recorded as runtimeReferences,
so the requester does not claim ownership of another package's product.
Runtime destinations cannot overwrite any installed product, CPS document
or installation manifest, including when --force is selected. Manifest
update failures remain part of the owning partial error report.

MSVC's normal successful build report now includes artifactReport, with
observed primary outputs, separate import libraries, explicitly requested
program PDBs and the actual package runtime graph. Check and failed builds
do not supply successful installed products. Normal native build artifact
reports now retain Plan dependencies, separate tool IDs and host/target
roles. Their existing linked/cached observations are consumed directly.

The native graph and CPS declarations must express the same required
runtime relation. An installed external dependency without a represented
observed node, a missing mapping, different configuration, or a resolved
runtime file outside the observed closure is reported explicitly before
installation. Runtime planning does not synthesize relations from DLL
names or search paths. A batch of independently merged configurations must
provide the actual graph/report for the selected source configuration.

Observed configuration metadata preserves x_cx_native_abi,
x_cx_native_target and x_cx_source_configuration. Normal MSVC project
consumption enforces an explicit exported archive/dylib ABI against its
actual family, architecture, toolset, SDK, CRT and source configuration.
Public CPS configuration labels are independent of that source spelling.

Native backends whose producer does not report a separate observed Windows
import library still cannot export a Windows DLL/import-library pair.
Ordinary ELF native products can use the same graph/runtime installation
path without a separate import artifact.

The cps_install_delivery.cpp unit source contains:
explicit temporary product construction, real installation, ordinary CPS
load/resolve of the result, replacement refusal, selected replacement,
missing inputs, source aliases and conflicting destinations. These are
test sources only and were not executed.

Further source tests cover the actual MSVC plan-to-execution-record report,
Windows DLL/import-library/PDB delivery, native Plan runtime edges and host
tools, workspace usage export, CRT refusal, and normal CPS resolution after
moving the installed prefix. No compiler, executable or test was run.
