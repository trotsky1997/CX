# MSVC manifest build stages

The MSVC project adapter now lowers named modules, native generated files and
precompiled-header groups into the actual build path. The existing
`cx build/check/run --compiler msvc` and `cx backend msvc build/check/run` entries consume
these stages. `plan` and `--dry-run` remain views and never report a compile as
completed.

## Named modules

```toml
name = "module-example"
cpp = 20
[safety]
mode = "legacy"
[toolchain]
compiler = "msvc"
[native]
kind = "app"
modules = true
sources = ["src/main.cpp", "src/math.ixx", "src/detail.cppm", "src/implementation.cpp"]
```

The source scanner consumes the shared source lexer and reports primary/module
partition names, interfaces, named imports, fragments and source byte offsets.
The project adapter scans every C++ unit in a module source set, including
ordinary importers. Compilation-unit IDs are separate from provider names, so
multiple implementation units can belong to the same named module.

Primary interfaces and exported partitions use `/interface`; implementation
partitions use `/internalPartition`. Each provider produces an identity-scoped
IFC. Relative partition imports resolve against their owning module, and an
ordinary implementation unit depends on its primary interface implicitly.
Foreign partition imports, duplicate providers, missing providers and cycles
receive explicit errors. A private fragment retains the primary identity.
The current manifest name path supports ordinary ASCII module identifiers.

The action graph orders IFC producers before their consumers and supplies
`/reference name=path`. Workspace dependencies export their IFC declarations
to dependent packages. Their family, architecture, toolset, SDK, CRT,
configuration and module language mode must match. C and C++ objects still
link through the package's app/static/DLL target; module ordering does not
replace the target's declared object order.

`check` compiles the IFC prerequisites, including their required object/debug
outputs, and then uses `/Zs` for implementation units and ordinary importers.
It skips final linking. This is distinct from an ordinary module-free check,
which declares no compiler output. The plan marks prerequisite actions with
`metadata.modulePrerequisite`.

Standard modules and external IFCs are supplied explicitly:

```toml
[[native.msvc.external-modules]]
name = "thirdparty"
ifc = "msvc-materials/thirdparty.ifc"
abi = { family = "msvc", target = "x64", runtime = "MDd", configuration = "dev", standard = 20, toolset-version = "14.40.33807", sdk-version = "10.0.22621.0" }
```

These values must describe the selected installed toolchain and the actual
material. An IFC binds compilation; any required provider object or library
must also be supplied as a link material. Importing `std` does not silently
build a toolset's standard module or infer a compatible IFC. Header imports
currently report the need for an explicit header-unit material; the manifest
adapter does not substitute PCH for header units. Conditional module
declarations/imports whose active branch needs preprocessing remain outside
the static scanner's supported subset.

## Precompiled headers

```toml
[native]
kind = "static"
sources = ["src/one.cpp", "src/two.cpp"]
precompile = { headers = ["include/prefix.hpp", "<vector>"], exclude = ["src/two.cpp"] }
```

An array of `{headers, sources}` groups is also supported. Each selected
compile identity receives an owned umbrella header and creator source in its
MSVC output directory. The identity includes its language mode, macros,
include paths, compile flags, CRT and configuration. The creator executes
with `/Yc` and produces `.pch` plus its object; consumers execute with `/Yu`,
`/Fp` and a forced include of that umbrella. The creator object joins the
package link. PCH inputs/output records from the shared helper become the
action graph's actual dependency/output paths.

Grouped C++ debug builds use `/Z7`, keeping creator and consumer debug records
independent of competing compiler PDB files. The final link PDB policy remains
unchanged. C consumers receive the configured prefix textually; this path
does not claim to create a C PCH.

Syntax-only checking removes PCH creation and consumption, then forces the
same umbrella as text. No PCH artifact is reported by that check. Combining
`native.modules` and `native.precompile` retains an explicit header-unit
boundary rather than silently changing the existing declaration's meaning.

Pure plans include the owned text under `materializations`. Execution creates
these files inside the MSVC identity directory before compiler actions. Paths
through symlinks/reparse points and paths escaping that directory are refused.

## Generated files

`native.generators`, `generators-dev` and `generators-release` use the existing
canonical `cx-generated-plan/1` planner and runner. Package action IDs are
scoped, local dependencies are preserved, and workspace dependencies order
their generation before dependent packages. Runner permissions, path rules,
limits and environment support are retained.

```console
cx build --compiler msvc --target windows-x64-msvc --allow-tools
cx backend msvc build --root . --allow-tools
```

Generation requires `--allow-tools` before any compiler action starts. The
executor checks the runner's `ok` report as well as thrown failures. A failed
or missing-output generator prevents module scanning and compilation.

A module source set with generators receives a deferred plan with
`planning: "awaiting-generated-module-sources"`; its compiler action list is
not presented as complete. Execution runs generation, rebuilds the manifest's
module graph from the generated sources and then schedules its real IFC and
compile actions. The resulting build writes its resolved compilation database.
The pure `compdb` entry refuses to replace a database with an incomplete
deferred module graph.

The separate `native.generateHeader` stdout-script sandbox remains unsupported
by this MSVC adapter. Use an explicit generator that declares and produces its
output file; the adapter does not replace the existing stdout sandbox with an
unrestricted process call.

## Explicit link materials and opt-in build state

`native.msvc.materials` consumes the shared `material_input` contract: `name`,
`kind = static|shared`, `linkLibrary`, optional `runtimeDll`, `includes`,
`libraryDirectories`, and an ABI with `target`, `crt`, `toolsetVersion`,
`sdkVersion`, `configuration` and optional explicit `family = msvc`.
The `runtime` CRT alias must agree with `crt`. Library inputs must be MSVC
`.lib` files. DLL directories enter the selected run closure. A foreign entry
in `dependencies` also requires a material whose `name` and `requirement`
match that exact declaration. This is supplied material integration, not an
automatic external package resolver or an inspection of binary ABI facts.

```toml
[native.msvc]
incremental = true
```

Build-state reuse is explicitly selected. It records the expanded command,
effective child environment, toolset/SDK/architecture/CRT/configuration and
ordinary file size/mtime observations. Compiler dependency files supply the
positive header/IFC dependency closure. Changed options, environment, inputs,
outputs or missing artifacts cause rebuilding. `--force` also rebuilds.
No content digest is computed by this path.

Only actions with a complete recorded dependency model can reuse artifacts.
Syntax checks still run. RC and final PE linking continue to rebuild because
their implicit dependency model is not claimed complete. Reports distinguish
`producedOutputs` from `reusedOutputs` and include the action's rebuild/reuse
reasons. The default retains full rebuilding and creates no incremental state.
These ordinary timestamp observations are build state, not a security or
reproducibility proof.

## Test source and scope

`tests/msvc_project_stages.py` contains 17 plan/error cases with the fixed
descriptor and `tests/fixtures/msvc_stages/` material. They cover source scan,
primary/partition/implementation/ordinary importer order, workspace IFC
transfer, fragments, IFC prerequisites for checks, PCH grouping and textual
checks, generation deferral/permission/failure, material identities and explicit
incremental selection. The one Windows runner-failure case executes only the
suite's text fixture and stops before compiler launch. `tests/msvc_state_environment.cpp`
adds the effective-environment invalidation and state-serialization case.

No compiler, build, test suite, hash operation, comparison, audit or baseline
was executed during this implementation. Strict, Cpp2, C++26/C++29,
reflection/contracts/proposal requirements and undeclared sanitizer profiles
retain their capability errors. Header-unit production, automatic standard
module sources, the stdout-header sandbox, complete foreign package resolution
and general linker/RC incremental reuse remain separate work.
