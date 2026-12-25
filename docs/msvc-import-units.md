# Explicit MSVC header units and standard-library modules

MSVC manifest projects now feed explicit header-unit and `std`/`std.compat` declarations into the same canonical compiler actions used by `compile`, `check`, `build`, response files, compilation databases and execution reports. Planning still reports `execution: not-started`; a completed compiler execution and its outputs are reported only by the existing executor.

## Header units

Enable `native.modules` and declare logical names, import spellings and physical headers:

```toml
[package]
name = "header-unit-app"
cpp = 20

[safety]
mode = "legacy"

[toolchain]
compiler = "msvc"

[native]
kind = "app"
modules = true
sources = ["header_main.cpp"]

[native.common]
includes = ["headers"]

[native.msvc]
runtime = "MDd"

[[native.msvc.headerUnits]]
name = "base"
kind = "quote"
header = "headers/base.hpp"

[[native.msvc.headerUnits]]
name = "value"
kind = "quote"
header = "headers/value.hpp"
imports = ["base"]
```

`header` is the unquoted logical spelling. Quote declarations default their physical path to the workspace root plus `header`; optional `path` can specify it explicitly. Angle declarations require `path`, such as a selected toolset's physical `include/vector`. No search of unrelated toolchain installations is performed. `imports` names other declarations and is ordered by the planner; missing dependencies, cycles and colliding generated output names fail as declaration errors.

A producer invokes the selected `cl` with `/exportHeader`, `/ifcOutput` and explicit `/Fo`, using the physical source path. It declares both IFC and object outputs. Explicit `/Fo` matters because MSVC does not otherwise emit an object for a header-unit build. Consumers receive `/headerUnit:quote` or `/headerUnit:angle` mappings from physical headers to their IFC files. These compiler switches are structured fields rather than free compiler options. See Microsoft's [exportHeader reference](https://learn.microsoft.com/en-us/cpp/build/reference/module-exportheader?view=msvc-160) and [headerUnit reference](https://learn.microsoft.com/en-us/cpp/build/reference/headerunit?view=msvc-160).

The manifest scanner associates source `import "...";` and `import <...>;` declarations with these materials. Quote imports can match the declared spelling or a physical path derived from the source directory and declared include directories. Unprovided imports retain their source file and byte offset in the error. Transitive declared header dependencies are supplied to consumers as well.

## `std.ixx` and `std.compat.ixx`

For standard named modules, use `package.cpp = 23` and select the local source files that belong to the selected MSVC toolset:

```toml
[native.msvc.standardLibrary]
moduleSourceDirectory = "C:/selected-toolset/modules"
stdIxx = "C:/selected-toolset/modules/std.ixx"
stdCompatIxx = "C:/selected-toolset/modules/std.compat.ixx"
standard = "latest"
modules = ["std", "std.compat"]
```

The default language mode for this explicit declaration is MSVC `latest`. Every C++ unit in that package receives the same actual `/std:c++latest` mode. Numeric `standard = 23` instead selects the existing `/std:c++23preview` capability path and rejects a descriptor without `cxx23Preview`. This does not declare C++26/C++29 support. The package's existing Strict, Cpp2, C++26/C++29, reflection/contracts/proposal refusals remain in force.

The source planner requires an explicitly selected toolset version of at least 14.35. It does not download, copy, synthesize or discover standard module source files. Optional `availableFiles` is a caller-supplied inventory restriction; explicit source paths are otherwise carried into real compiler inputs and fail through the executor if unavailable. Header-unit producer support requires toolset 14.29 or newer. An explicit false `headerUnits` or `standardLibraryModules` capability in a supplied toolchain descriptor also refuses that path.

`std.compat` automatically requires `std`. If no `modules` list is supplied, `stdCompatIxx` selects both modules; without it, only `std` is selected. Both IFCs are produced before a `std.compat` consumer, and both corresponding object files enter the final link/archive object list. The implementation follows the build shape documented in Microsoft's [standard-library module tutorial](https://learn.microsoft.com/en-us/cpp/cpp/tutorial-import-stl-named-module?view=msvc-170).

## Identity and workspace use

Provider output directories include toolset, SDK, target architecture, CRT runtime, configuration and actual language mode. Imported IFC material identity contains the same tuple. C++ consumers of a package's generated header/standard materials must share their explicit defines, undefines, include paths, options, force-includes, exception and RTTI settings. This first implementation rejects differing per-file material profiles rather than choosing one silently.

CPS compile usage that was already merged into project units is retained in the producer profile; CPS link/runtime material fields on the target are left intact.

For a workspace, declare and build standard-library sources in one provider package and link that package through the existing dependency graph. Its IFC exports are available to consumers. A consumer that does not rebuild those sources can select the matching mode with:

```toml
[native.msvc]
moduleStandard = "latest"
```

Numeric `moduleStandard` must match package `cpp`. `latest` requires package `cpp=23`. Conflicting `moduleStandard` and `standardLibrary.standard` values are errors. Multiple packages supplying conflicting IFC providers are still rejected. The stage does not reuse an IFC from a different backend, CRT, architecture, configuration or language mode.

## Actual command paths

Existing `cx build`, `cx check` and `cx run` MSVC branches consume the manifest graph. The explicit `cx backend msvc plan/build/check/compdb` paths use the same actions. A `check` compiles header and named-module IFC prerequisites, then applies `/Zs` to ordinary consumers; it does not report a prerequisite plan as a successful compile and does not perform a final link.

Deferred native generators still run through the existing `--allow-tools` contract and `runner.ok` handling, followed by a fresh module-source scan. Planning a generated module graph leaves compiler actions deferred. No generator permission or sandbox boundary is relaxed by these declarations.

## First-stage limits

- Header-unit declarations are local to the package. This stage does not add automatic cross-package header material discovery.
- `native.precompile` under `native.modules` continues to require a different explicit declaration; it is not silently treated as a PCH. Use `native.msvc.headerUnits`.
- A source importing standard named modules and header units together is rejected by this profile. This does not scan every textual include inside an SDK source or claim complete preprocessing dependency discovery.
- Standard module support uses supplied MSVC source and the toolchain's real language mode; it does not implement a new standard library or guarantee every MSVC release supports every C++23 feature.

## Unit sources

The actual-main C++ unit sources are `tests/msvc_std_module.cpp`, `tests/msvc_header_units.cpp` and `tests/msvc_import_units.cpp`. They exercise canonical action fields, profile identity, dependency/reference order, IFC prerequisites, linked object closure and explicit error paths.

`tests/msvc_project_imports.py` adds 11 fixed-input project planning, compilation-database and `check --dry-run` cases. `tests/fixtures/msvc_imports/toolchain/modules/*.ixx` are tiny self-authored planning fixtures, not Microsoft's standard library files. These tests never invoke a compiler.

All sources were written without compiling, running tests, executing a compiler/generator, hash checking, cross-review, baseline work or performance work.
