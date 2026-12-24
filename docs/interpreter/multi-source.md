# Native project interpretation

`cx run --mode interpret` now passes the complete local native application's
source set through CXC's native LowIR interpreter route. The same behavior can be
selected in the manifest:

```toml
[package]
name = "local-calculator"
cpp = 23

[native]
kind = "app"
sources = ["main.cpp", "calculate.cpp"]

[execution]
mode = "interpret"
source = "main.cpp"

[execution.limits]
steps = 1000000
memory = 16777216
input = 16777216
output = 1048576
```

The application may declare one to 256 same-language C or C++ translation units.
`execution.source` is optional; when supplied it must be one of the native
sources. It becomes the primary source and default program name in `--argv`
mode without discarding the other sources. Paths keep the existing project-root
native-source rules, and duplicate normalized paths are rejected.

C source sets use the existing `native.cStandard` and `native.gnuC` settings;
an explicit `native.cxxForC` sends every C file through the C++ frontend.
Mixed language sets without that explicit override are rejected. A standalone
Cpp2 source keeps its existing owned translation path; multiple Cpp2 sources are
not enabled by this change.

Common/dev frontend flags, macro definitions and include directories are retained.
Multi-source `native.perFile` / `perFileDev` settings must result in the same
frontend arguments for every selected source; differing settings return an error
instead of being applied to the wrong source. Move shared settings to
`native.common` or `native.dev`.

The product invokes the real CXC driver. CXC lowers each source independently and
keeps private LowIR outputs alive until the interpreter has read and executed the
merged program. A lowering error identifies its source and stops the remaining
pipeline. Native machine-code linking, dependency packages, module compilation,
generators, resources and release instrumentation remain compile-mode actions.
Module source suffixes and native interface annotations can reach the native
parser, which returns structured `unsupported` for actual module/import/export
constructs; no source removal or header substitution implements module semantics.
See [the native module boundary](module-boundary.md).
The interpreter's existing partial language and external-call limits still apply.

`execution.limits.input` is a nonnegative raw-byte budget forwarded as
`--interpret-max-input`. Explicit byte input, line input and `getchar` share
the budget; JSON interpretation deliberately does not consume program stdin.
Source may explicitly include `<cx/interpreter_io.hpp>` to use bounded raw-byte
imports or owning memory-stream handles. These imports do not perform host-file
discovery or open host files.

The command-source units and explicit local CLI cases cover multi-source C/C++,
primary-source argv ownership, mixed-language rejection, duplicate/Cpp2 limits,
and input budget forwarding. They were written without executing builds or tests.
