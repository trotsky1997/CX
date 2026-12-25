# Explicit native CPS delivery

The normal native-package path now consumes public headers/files, completed
per-configuration reports, explicitly mapped MSVC IFCs and selected installed
runtime dependencies. The CLI still separates observation/export from delivery:

    cx interop cps export-workspace --from WORKSPACE --installation workspace-map.json --artifacts reports.json --destination PREFIX
    cx interop cps install-package --installation native-layout.json --artifacts reports.json --destination PREFIX

The first command returns owning CPS documents and installation/runtime plans.
The second copies the selected existing files, writes the CPS documents and
owning installation manifests, then performs the requested runtime delivery.
The source-writing task that added these entries did not build, execute or run
their unit tests.

## Header and interface packages

An interface-only package needs no fabricated build result. Omit --artifacts
when there are no binary or module bindings:

    cx interop cps install-package --installation headers.json --destination PREFIX

Example headers.json, with the source roots changed to the chosen checkout:

    {
      "format": "cx-cps-native-package-layout/1",
      "packages": [{
        "package": "Geometry",
        "version": "1.0",
        "sourceRoot": "C:/chosen/source",
        "descriptor": "lib/cps/Geometry/Geometry.cps",
        "description": {
          "cps_version": "0.15", "name": "Geometry", "version": "1.0",
          "default_components": ["Headers"],
          "components": {"Headers": {"type": "interface"}}
        },
        "publicHeaders": [{
          "component": "Headers",
          "sourceRoot": "C:/chosen/source/include",
          "installInclude": "include/Geometry",
          "headers": ["geometry.hpp", "detail/point.hpp"]
        }]
      }]
    }

Only listed files are delivered. There is no recursive header discovery.
The exporter records relocatable include usage and ordinary component file_sets.
The installer owns each delivered file and records its component. A package
without configurations can contain only interface/symbolic components.

The publicFiles array is the lower-level spelling:

    {
      "source": "generated/version.hpp",
      "destination": "include/Geometry/version.hpp",
      "component": "Headers",
      "kind": "generated",
      "includeDirectory": "include"
    }

Kinds are header, metadata and generated. Sources are absolute or relative to
the package's absolute sourceRoot and must remain within it. Generated files
must already exist; export/install do not execute their producers. All install
destinations are ordinary prefix-relative paths. Existing symlink/reparse,
destination collision, source-alias and explicit replacement boundaries remain
in the delivery path.

## Actual configuration reports

A single normal build response or its artifactReport object remains accepted.
To deliver several actual configurations, --artifacts names an owning bundle:

    {
      "format": "cx-build-artifact-reports/1",
      "reports": [
        {"artifactReport": {"format": "cx-build-artifacts/1", "...": "actual Debug build report"}},
        {"artifactReport": {"format": "cx-build-artifacts/1", "...": "actual Release build report"}}
      ]
    }

The abbreviated objects above must be replaced by the complete returned report
objects. The input does not follow report filenames or obtain missing builds.
Each package's configurations map sourceConfiguration, such as dev/release,
to public CPS names, such as Debug/Release. Each selection consumes the report
with its actual native target and source configuration. Set package.target
explicitly when a bundle contains multiple targets. Missing configurations,
conflicting graph identities and incompatible product destinations are errors.

Products, import libraries and PDBs retain their own report records and ABI
fields. Configuration-specific files need distinct destinations. A common
explicit public header is owned once when it is identical across configurations.
The top-level installed manifest remains consumable by the normal installer;
configurationManifests also retains each configuration's original ownership
records. Runtime staging selects the same configuration's actual native graph.

## Observed MSVC IFC delivery

A completed successful MSVC build now includes produced/reused IFC records in
artifactReport.modules. A record comes from the real module compile action's
declared IFC output and completed execution output set. Checks or unobserved
outputs do not become build products. Compiler identity uses the selected MSVC
toolsetVersion, target, CRT and language mode; it does not inspect filenames or
claim a separately queried cl.exe binary version.

A package modules entry selects one observed named module or partition:

    {
      "component": "Core", "node": "geometry", "name": "geometry",
      "configuration": "Debug", "sourceConfiguration": "dev",
      "kind": "prebuilt_bmi",
      "destination": "lib/ifc/Debug/geometry.ifc",
      "metadataDestination": "lib/cps/Geometry/Geometry.Debug.modules.json",
      "identity": {
        "compiler": "msvc", "compiler_version": "14.40",
        "target": "windows-x64-msvc", "abi": "msvc",
        "cpp_standard": "20", "stdlib": "msvc", "bmi_format": "ifc",
        "toolset": "14.40", "crt": "MDd"
      },
      "requirements": {"imports": [], "compileFeatures": [], "definitions": [],
                       "compileFlags": [], "includes": []}
    }

These values must describe the selected observed producer. The entry's package,
version, node, module name, configuration, target and structured MSVC ABI must
agree with the actual record. Each component/configuration has one explicitly
selected metadataDestination. The normal exporter writes a
cx-cps-msvc-modules/1 document, adds cpp_module_metadata with the existing
target/compiler/toolset/CRT/public-configuration identity, and records the IFC
paths in ordinary embeds file sets. The existing MSVC CPS consumer reads that
document and supplies its explicit IFC references to the real compiler graph.
Header usage and declared module compile requirements remain available.

The normal delivery subset is MSVC named/partition IFC material. It does not
claim a generic ABI for GCC/Clang BMIs or an installed header-unit adapter.
An IFC does not replace its library/object linkage: map the real library product
through the existing artifact bindings when that module requires one. The
standalone bmi_delivery API retains its broader explicit descriptor model;
normal consumers reject combinations they cannot express.

## Explicit external installed runtime relations

externalRuntime connects an observed reachable graph node to an explicitly
selected installed CPS component:

    {
      "node": "cps:Vendor",
      "descriptor": "C:/chosen/vendor/lib/cps/Vendor/Vendor.cps",
      "package": "Vendor", "version": "1.0", "component": "Vendor",
      "configuration": "Debug", "sourceConfiguration": "dev",
      "target": "windows-x64-msvc"
    }

The node may be the installed dependency node, or the actual native consumer
node carrying that explicit relationship. The selected component must also be
runtime-selected by the ordinary CPS resolver from the exported package's real
requirements. Merely listing an arbitrary file is insufficient. Descriptors are
local, explicit and loaded with their normal package supplements; no dependency
package search or fetch occurs. Every transitive external runtime file needs a
represented relationship. Files must belong to the selected installed prefix.
Import libraries and host build tools are excluded from DLL runtime delivery.
Target/configuration errors and missing relationships remain explicit.

The runtime copy uses the same existing runtime planner and delivery operation.
Already installed colocated products remain borrowed runtime references; newly
copied external runtime files become owned files of the requesting installation.

## Installed information and offline consumption

Read only an explicitly selected owning manifest:

    cx interop cps installed-component --from lib/cps/Geometry/Geometry.install.json --destination PREFIX --name Geometry --component Headers

An optional --configuration selects a declared public configuration. Files and
generated documents are reported separately from borrowed runtimeReferences.
The query does not open or inspect artifact paths.

Resolve a complete explicit installed dependency set:

    cx interop cps offline-usage --from PREFIX/lib/cps/App/App.cps --file VENDOR/lib/cps/Vendor/Vendor.cps --name App --configuration Debug

This calls the ordinary CPS resolver over these explicit packages, including
their normal adjacent supplements. It does not use CPS_PATH, default dependency
search prefixes or network acquisition. Missing packages remain resolver
errors. The output contains the selected components and owning usage records.

Host tool export helpers in cps_native_tool_exports are registered as explicit
C++ APIs and source units. A hostTools native-layout CLI mapping is not connected
in this stage. No host tool is launched by these APIs.
