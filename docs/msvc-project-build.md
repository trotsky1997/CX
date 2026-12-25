# Native MSVC project commands

The project command entry selects MSVC for a package whose evaluated
`toolchain.compiler` is `msvc`, or when the caller selects `--compiler msvc`.
`cx build`, `cx check` and `cx run` use the selected package and its local
workspace dependency graph. `--workspace` adds the other workspace members to
the build roots while preserving the selected run target.

An explicitly declared legacy C++20 application can use:

```toml
name = "example"
cpp = 20

[safety]
mode = "legacy"

[toolchain]
compiler = "msvc"

[toolchain.msvc]
host = "x64"
target = "x64"
# installation-root = "C:/Program Files/Microsoft Visual Studio/2022/Community"
# sdk-root = "C:/Program Files (x86)/Windows Kits/10"

[native]
kind = "app"
sources = ["src/main.cpp"]
output = "example"

[native.common]
includes = ["include"]
defines = ["EXAMPLE_FEATURE=1"]

[native.msvc]
runtime = "MDd"
exceptions = "sc"
rtti = true
libraries = ["user32.lib"]
resources = [
  { source = "assets/example.rc", inputs = ["assets/example.ico"] }
]
manifest = { source = "assets/example.manifest", resource-id = 1 }
```

```console
cx build --target windows-x64-msvc
cx check --target windows-x64-msvc
cx run --target windows-x64-msvc -- "argument with spaces"
cx backend msvc plan --root .
cx backend msvc compdb --root . --out compile_commands.json
cx backend msvc run-plan --root .
```

`windows-x86-msvc` and `windows-arm64-msvc` select x86 and ARM64 compile/link
targets. The evaluated Machine and `toolchain.msvc.target` must agree. A run
request for a different host architecture requires an explicit
`hostEmulation` declaration in its toolchain descriptor.

The toolchain request accepts `installation-root` or `toolset-root`,
`toolset-version`, `sdk-root`, `sdk-version`, `host`, `target`, `inherit-path`,
`source-dependencies` and `cxx23-preview`. Tool discovery supplies the child
environment and exact tool paths; the build leaves the parent process
environment unchanged. C++23 preview requires its declared capability.

## Build and check behavior

`build` executes a dependency ordered action sequence. C/C++ source paths,
macros, include paths, CRT selection, exception/RTTI settings and debug outputs
reach `cl.exe`. Capable toolchains produce per-unit `/sourceDependencies`
files. Successful compiler actions consume these files into their build report.
Long compiler, linker and librarian argument vectors use UTF-16LE response
files with the original argument vector retained for compilation databases.

Application, static library and DLL targets use distinct `.exe`, `.lib` and
`.dll` artifacts. Each static library is archived independently. Its external
library requirements and search directories propagate to the final PE linker.
DLL consumers link the DLL's import `.lib`; run actions prepend the selected
dependency closure's DLL directories to the child `PATH`. A requested import
library is an expected build artifact: a linker success that produces no such
file becomes a failed build report.

Explicit `.rc` inputs compile through `rc.exe` before linking their `.res`
outputs. Explicit manifest fragments merge into the final LINK embed operation,
using resource ID 1 for applications and 2 for DLLs by default. Resource payload
files belong in the resource's `inputs` array.

`check` executes `/Zs` compiler actions for the selected C/C++ closure. Its plan
declares no object, PDB, resource or link outputs. A plan carries
`execution: "not-started"`; completed check/build reports carry actual tool
statuses and diagnostics. `run` builds first and emits one report containing
both the build and program outcome.

Output directories include toolset version, SDK version, architecture, CRT,
configuration and package identity. Linked packages must agree on their
declared backend/toolchain/CRT/configuration identity. External object inputs
require a full compatible ABI declaration. The graph does not infer ABI facts
from a filename or reuse GNU/Clang build artifacts.

## Explicit requests and test source

`cx backend msvc plan --from request.json --root <directory>` accepts a supplied
`cx-msvc-toolchain/1` descriptor plus `units` and a `target`, or a
`cx-msvc-native-project/1` package `graph`. The plan retains its graph and run
target. `mode: "syntax-only"` selects check planning. `compdb` exports a
standard compilation database array through `--out`; its console report wraps
the same array as `cx-msvc-compilation-database/1`. `run-plan` returns the
program action and child environment without launching it.

The fixed descriptor in `tests/fixtures/msvc/project.json` names placeholder
tools for plan unit cases. It describes a static library, a DLL with explicit
resource and manifest inputs, an application, and an independent workspace
member. `tests/msvc_backend.py` covers graph order, argument mapping,
compilation databases, run planning, architecture mapping and explicit error
paths. These test sources have been written without executing the suite.

## Current scope

The project adapter accepts explicitly legacy native source sets and local
workspace dependencies. Strict, Cpp2, C++26/C++29, reflection/contracts/proposal
requirements and undeclared sanitizer profiles receive capability errors.
Manifest named-module graphs, native generators and grouped C++ PCH now use the
actual MSVC project pipeline described in [MSVC project stages](msvc-project-stages.md).
Header-unit imports and the separate `native.generateHeader` stdout sandbox
remain explicit boundaries. Foreign package dependencies use supplied MSVC
material/ABI records with their declared requirement. Build execution requires
a native Windows host and installed declared tools. This source implementation
has not been compiled or run during this task.
