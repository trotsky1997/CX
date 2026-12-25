# Observed workspace export and installation

The ordinary workspace exporter can attach actual native/MSVC product
observations while retaining its existing public usage and dependency model:

    cx interop cps export-workspace --from workspace-root --installation workspace-map.json --artifacts build-report.json --destination selected-prefix > observed-workspace.json
    cx interop cps install-package --installation observed-workspace.json --artifacts build-report.json --destination selected-prefix

These commands are usage examples. They were not executed for this source
batch. --force explicitly permits replacement during installation.

workspace-map.json retains format cx-cps-workspace-installation/1,
platform, packages, configuration mappings, include mappings and dependency
visibility/reference declarations. Its additional nativeLayout object uses
the same cx-cps-native-package-layout/1 format as install-package.

Each nativeLayout package supplies package, version, descriptor and its
configuration artifact bindings. description is supplied by the normal
workspace exporter, so public includes, definitions, module metadata and
dependency references are not recreated in a separate model. The selected
native layout must cover every selected workspace package, match its
version and retain the declared descriptor destination.

For example, a binding inside a Debug configuration can contain:

    {
      "node": "front",
      "destination": "lib/Debug/Front.dll",
      "linkDestination": "lib/Debug/Front.lib",
      "debugDestinations": {"program-pdb": "symbols/Front.pdb"}
    }

sourceConfiguration names the actual build configuration, such as dev.
configuration names its installed CPS spelling, such as Debug. The app
package can also request:

    "runtimeStages": [
      {"node":"app","configuration":"Debug","destination":"bin"}
    ]

The returned files contain ordinary primary and configuration CPS
documents with observed runtime and link locations. installationPlans
retain explicit source/destination records; runtimePlans retain the actual
native graph and resolved CPS runtime selection. Export copies no artifact
and runs no producer. nativeLayout in the owning result contains the filled
public descriptions and is accepted directly by install-package.

Providing --out to export-workspace retains its existing directory behavior:
it writes CPS files into that directory. Capture its owning JSON output
separately when using the full result as the subsequent installation input.

Installation prepares observed products and runtime relations before
delivery, copies declared products/documents, and then uses stage_runtime
for the selected local runtime files. Reports preserve partial delivery
and staging failures. This is explicit local installation, with no package
hooks, executable launch, arbitrary dependency discovery or inferred
import-library outputs.

Source integration tests exercise normal export_workspace_installation,
observe_workspace_installation, native_package_layout_input and
install_observed_native_packages in sequence. They have not been run.
