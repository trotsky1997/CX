# MSVC and CPS project consumers

This stage is source-only. Build commands, tools, tests, fixture constructors
and applications have not been executed.

An ordinary MSVC project can declare an explicit PCH creator:

    [native.msvc.pch]
    header = "prefix.hpp"
    creator = "creator.cpp"
    force-include = true

Both creator.cpp and its consumers belong in the ordinary native source
list. The creator must contain the matching include spelling. The declaration
uses the actual compile action builder's effective switches, target
architecture, configuration and CRT. All participating ordinary C++ units
must have the same effective switches. C units remain ordinary C units.
PCH output stays in the project's toolset/SDK/target/CRT/configuration output
tree and the configuration planner adds its explicit identity components.

The actual creator action runs first with /Yc and consumers use /Yu and the
same /Fp output. Debug units use /Z7 to avoid sharing incompatible compiler
PDB files. The explicitly declared creator object occurs once in linker
inputs. During check, this user-owned source is still syntax checked; only
synthetic PCH creators from native.precompile retain the existing skip rule.
Consumers check with explicit forced includes rather than pretending that
/Zs produced a PCH.

toolchain.msvc.pch can supply the same declaration as a default; a package's
native.msvc.pch takes precedence. The explicit creator mode is currently
separate from named modules/header units, staged Cpp2, and native.precompile.
Those combinations fail explicitly. Existing CXC Strict and language
capability refusals are retained; this feature does not implement C++29 in
MSVC or replace the Cpp2 Strict stage.

For wholly local named-module graphs, module_actions now consumes the
normalized partition planner's provider order. The ordinary graph traversal
still builds real actions, /reference arguments and IFC paths using the
complete existing toolchain/SDK/target/CRT/configuration/standard identity.
Header-unit and installed external graphs continue through their existing
specific traversal.

CPS installed cx-cps-msvc-modules/1 metadata can now explicitly name
module:partition providers and relative :partition imports within the same
primary module. A consumer outside that primary module cannot import its
partition directly. The external import closure is complete, ordered and
bound to the declared IFC files; it still requires exact ABI metadata,
explicit selected CPS coordinates and existing local IFCs.

When an installed component declares file_sets, every metadata IFC must
belong to those expanded explicit file sets. The metadata format classifies
these records as prebuilt BMI inputs. This adapter does not guess module
sources from an extension, build a producer or claim header-unit metadata
support.

Successful /sourceDependencies results now feed the action's actual named
and header IFC bindings, generator output providers, ABI and package
identities into dependency_context_report. Reports identify unresolved
bindings and preserve source matching. Incomplete closure is unavailable
for incremental reuse. Declared identity changes force the existing rebuild
path; identities and the owning context report are persisted only after
successful actions. Environment names can appear in the report; environment
values remain in the existing private action observation rather than the
public context report.

An enabled runtime-stage may additionally select explicitly supplied import
metadata:

    [native.msvc.runtime-stage.selection]
    imports = ["front.dll", "KERNEL32.dll"]
    system-dlls = ["kernel32.dll"]

The real target/configuration and already declared component DLL materials
feed select_pe_runtime_dlls. Selected declarations go through the existing
stage_runtime_dlls path before the owned program starts. Unresolved or
ambiguous imports prevent starting it. Names are case-insensitive DLL
basenames. System names are an explicit caller assertion. The consumer does
not parse the PE import directory automatically, infer DLLs from import
libraries or search arbitrary directories. Without selection, the existing
declared runtime-file staging behavior remains.

Source tests include real action arguments and order, creator check coverage,
effective-switch rejection, configuration-separated PCH outputs, generator
and IFC dependency provenance, installed partition /reference closure and
runtime selection/delivery cases. They are registered but have not run.

The normal successful MSVC build report now includes a standard
artifactReport. It records only primary and companion products present in
the actual producedOutputs/reusedOutputs records. The project's package
identity and actual runtimeDependencies graph accompany those observations.
Separate import-library outputs retain their ABI and explicit program PDB
outputs retain their own observed state. Raw action plans, syntax checks
and failed builds do not become successful product reports.

Observed CPS export writes the complete recorded native ABI into each
installed component configuration. The normal MSVC project consumer refuses
an explicitly recorded archive/dylib identity that differs in backend,
architecture, toolset, SDK, CRT or source configuration. This adds no ABI
claim for older descriptors that did not supply such a record.
