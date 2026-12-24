# Built-in Cpp2 before MSVC compilation

Normal `cx build`, `cx check` and `cx run` can stage ordinary Cpp2 translation
units for an explicitly selected MSVC project. The sequence is built-in CXC Cpp2
translation, a mandatory local hosted CXC Strict syntax invocation, and actual
`cl.exe` compilation of the generated C++. Linking and execution use the existing
MSVC project graph, library/DLL selection, CRT and architecture identity.

```toml
[package]
name = "cpp2-app"
cpp = 20

[safety]
mode = "strict"

[toolchain]
compiler = "msvc"

[cppfront]
mode = "mixed"

[native]
kind = "app"
sources = ["src/main.cpp2"]
```

Use the existing `toolchain.msvc` discovery configuration to select the Visual
C++ toolset and Windows SDK. Execution also requires a local hosted x86-64 CXC
SDK with the built-in Cpp2 and Strict frontends. The MSVC compiler selection is
kept separate from this CXC frontend provider.

## Actual stages

Planning and `--dry-run` do not locate or execute the CXC frontend. A pending
plan has `planning = "awaiting-cpp2-strict-preconditions"`, `deferredCpp2 = true`
and `cpp2Stages` describing the source, standard and mandatory frontend scope.
Its compiler actions remain pending because the actual translator owns generated
file names and include closure. The plan never labels translation or Strict as
successful.

At execution, the existing declared generators run first and retain their
`--allow-tools` requirement. Each Cpp2 unit then uses `Cppfront::translate` and the
existing built-in generated-file/source-map handling. The resulting C++ is
checked by the selected CXC executable with explicit `--backend=gcc`,
`-fcx-safety=strict` and `-fsyntax-only`. Project defines, undefines, include
directories, supported exception mode and RTTI setting are carried into this
precondition. The frontend support include directory follows the native Cpp2
consumer's system-include rule.

Only after every required Cpp2 precondition succeeds are real `cl.exe` actions
constructed. They compile the actual generated C++ with the selected MSVC
standard/CRT/configuration. `/Zc:__cplusplus` exposes the selected C++ mode to
generated code. A failed translation or Strict stage reports its phase and starts
no MSVC compiler or linker action. `cx check` subsequently runs the actual MSVC
`/Zs` syntax action; `cx run` reaches application execution only after both
frontends and the existing build/link sequence succeed.

The Strict stage is explicitly a
`local-hosted-generated-cxx-precondition`, with `msvcTargetProof = false`.
It analyzes the generated source using the local CXC GNU frontend and hosted
headers. It does not establish MSVC data layout, ABI, CRT behavior, equivalence of
platform-specific preprocessing branches or complete target safety. The actual
MSVC invocation independently determines acceptance for its target. A source
that one frontend rejects fails the build; the adapter does not skip that
frontend to obtain an executable.

## Supported first-stage profile

The initial profile uses the MSVC x64 target and package `cpp = 20` or `cpp = 23`.
C++23 additionally requires the selected descriptor's explicit `cxx23Preview`
capability. No MSVC C++26/C++29 capability is declared.

Each compiled C++ source in a Strict Cpp2 package must be a `.cpp2` unit. Include
`.h2` headers from those units rather than listing headers as translation units.
Explicit `.rc` resources remain available. Existing MSVC workspace dependencies
and library materials keep their actual backend/CRT/configuration identities;
the CXC precondition must still accept the Cpp2 unit and declarations it consumes.
The adapter does not turn a legacy dependency into a Strict-verified component.

The initial path refuses named modules, standard/header-unit IFCs, PCH and forced
includes for Cpp2 units. Exception settings are `sc` or `none`; asynchronous
exceptions are not mapped. Free compiler switches are limited to the existing
warning levels, `/WX` controls, `/permissive-` and `/Zc:__cplusplus`. Other switches
fail explicitly because silently ignoring a semantic MSVC switch in the CXC
precondition would misrepresent the checked input. Pure Cpp2 mode remains the
built-in translator's existing explicit `cppfront.mode = "pure"` choice.

Cpp2 requires the `strict` mode in this staged path. `legacy` cannot disable the
precondition, and `verified` is refused rather than being treated as the same
guarantee. Ordinary C/C++ MSVC projects retain their existing explicit legacy
boundary; this implementation does not silently claim CXC Strict for their units.

## Commands, dependencies and diagnostics

Build/check reports include `cpp2Frontends` with the actual generated products,
frontend identity, CXC program and argv, return status, raw output and mapped
diagnostics. MSVC action inputs include the original Cpp2 sources, the generated
translation closure and its map files, in addition to normal MSVC dependency
records. The precondition runs on every requested build/check before object reuse
is considered by the existing incremental engine.

The compilation database names generated C++ as `file` and retains replayable
MSVC argv. Its `cx` extension records the original Cpp2 source and map format.
Exporting a database from a pending Cpp2 plan fails explicitly; a completed
build/check writes the resolved database in its MSVC identity directory.

Both the CXC precondition and MSVC structured diagnostic records use the current
translation's in-memory maps. Only exact generated line entries map back to the
original source. The original generated location remains attached, the mapped
precision is one source line and column is 1. Generated columns, excerpts and
fixes are not presented as original-source edits. Unmapped generated helper lines
keep their generated location. Diagnostic text from the actual compiler remains
available unchanged; diagnostics do not select arbitrary map files from disk.

## Unit sources

`tests/msvc_cpp2.cpp` is an independent-main unit source for pending-plan state,
mandatory Strict command composition, source input/metadata wiring, generated
MSVC build/check actions, real graph ordering and sparse source-map behavior.
It constructs composition fixtures; these fixtures are never reported as actual
Strict evidence.

`tests/msvc_cpp2_project.py --cx PATH_TO_CX` contains planning/error cases and
ordinary `cx build/check/run --dry-run` entry cases. Its selected toolchain files
are explicit non-program fixtures and are never launched by those cases.
`tests/fixtures/msvc_cpp2` supplies the Cpp2 project and included header.

Implementation and unit sources were written without compiling, running tests or
executing either compiler in this development stage. Actual Windows toolchain
acceptance is therefore not claimed as an observed result.
