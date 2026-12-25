# Host tools in the normal native layout

The existing install-package/export-workspace paths now consume a package's
explicit hostTools array. No extra CLI flags are required. A mapping selects a
completed observed role=host artifact; target-role executables are not silently
relabelled as host tools.

    {
      "node": "@host:generator",
      "component": "Codegen",
      "destination": "tools/bin/Generator.exe",
      "sourceConfiguration": "dev",
      "configuration": "Debug",
      "hostTarget": "windows-x64-msvc",
      "observedPackage": "generator",
      "observedVersion": "2.0",
      "attachToComponents": ["Library"],
      "runtime": [{
        "node": "@host:generator-runtime",
        "destination": "tools/bin/GeneratorRuntime.dll"
      }]
    }

The exact node IDs, source configuration, package/version and host target come
from the supplied actual build report. observedPackage/observedVersion are
optional additional constraints. A reportTarget can select a particular native
report target in a bundle. Different observations of the same coordinate remain
an error. Source paths and successful produced/reused states must already exist
in the completed report; the exporter does not run a producer.

Host executable products are owned files with kind=tool. Optional DLL/shared
companions are kind=host-runtime and must be actual host dependencies reachable
from that tool in the report's runtimeDependencies graph. For MSVC the tool and
companion must agree in their actual architecture, toolset, SDK, CRT and source
configuration. No import library or ambient system DLL is substituted for a
runtime companion. Destinations remain explicit and collision-checked.

The exporter uses a normal CPS executable component, per-configuration location,
and x_cx_host_tool/x_cx_host_runtime metadata. Public paths remain @prefix@
relative. The owning manifest retains observed package/version, native ABI and
source provenance separately. includeInDefaultComponents is opt-in.

attachToComponents adds an ordinary compile_requires component reference.
The normal resolver now preserves tools from compile-mode dependencies. The
selected tool appears in Usage.tools; it does not become a target library or
Usage.runtime_files entry. Target runtime staging continues to use its native
graph and resolved target runtime files. Tool delivery itself never executes
the tool or changes loader search paths.

The same explicit mapping can be consumed by:

    cx interop cps install-package --installation LAYOUT.json --artifacts REPORT_OR_BUNDLE.json --destination PREFIX
    cx interop cps export-workspace --from WORKSPACE --installation WORKSPACE_MAPPING.json --artifacts REPORT_OR_BUNDLE.json --destination PREFIX

The latter retains normalized source locations in its owning nativeLayout.
Standalone layout-relative source roots refer to the mapping file; workspace
export roots refer to the explicitly selected workspace. Both remain explicit
file declarations.

## Actual self packages

examples/cps-self-use provides mappings for the real cx, cx-core, cx-model,
cx-tensor and cx-gpui manifests with explicit Windows GNU/Linux profiles,
public header deliveries, native node bindings and dev/Release report
selection. The independent consumer includes the installed header facade,
uses owning Tensor results and a GPUI View/DataTable and serializes through
cx-model. See that example's README for the normal export/install commands.

The cx executable mapping uses exportCompileUsage=false. This suppresses its
private compiler include/link flags from a client executable component.
Private dependency mappings retain explicit PRIVATE visibility; they are not
turned into public CPS requirements. Libraries still retain their public
include/compile/link usage. The normal self-public-layout C++ adapter reuses
the same workspace and native layout APIs.

These presets require actual product reports. They do not provide binaries,
claim a successful build or establish interoperability for generic CXC BMIs.
The MSVC installed module path remains the explicit observed IFC subset.

## MSVC diagnostics and identity

Normal captured compiler/linker action reports additionally expose
nativeDiagnosticLinks. It retains native emitted coordinates and related notes,
the actual action unit/working directory/graph target, ABI context and output
truncation state. A supplied sourceLinks array maps only exact generated
line/column pairs to original pairs. Zero columns match only unspecified
columns; no source coordinate is interpolated. Existing CPP2 mapped diagnostics
remain on their original path.

An explicit raw compile unit may provide:

    {"sourceLinks":[{
      "generated":"generated.cpp","generatedLine":7,"generatedColumn":3,
      "original":"original.cpp2","originalLine":4,"originalColumn":2
    }]}

Native CPS MSVC library selection consumes the explicit ABI compatibility
helper and retains the existing exact identity checks. A declared native target
must match the actual MSVC target. CRT and build configuration are independent
explicit choices: compatibility compares producer/consumer CRT and configuration
without assuming that every dev build uses /MDd or every release build uses /MD.

examples/msvc-cpp2-library keeps ordinary C++ library code explicitly legacy and
the CPP2 app explicitly Strict. Built-in translation and the actual hosted CXC
Strict precondition remain mandatory before cl.exe. MSVC C++29 and native MSVC
Strict enforcement are not supplied by that example.

This stage added source, source tests, recipes and normal registrations. No
build, installation, tool launch or tests were executed by the agent.
# Shared host runtime ownership

Several explicitly exported host tools can now name the same host-runtime DLL
destination. The normal install-package preparation copies it once when its
actual observed source, node, package/version, host target, source/public
configuration and ABI all match. Each tool retains its own x_cx_host_runtime
relationship. Different artifacts or identities still collide rather than
silently choosing one.

The owning file record retains its primary component and a components array of
all owning tool components. The normal installed-component query includes that
file for every listed owner. offline-usage continues to return both executable
tool paths through compile_requires; the shared host DLL stays outside target
runtimeFiles. No host tool is launched and no loader environment is modified.

