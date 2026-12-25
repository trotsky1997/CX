# Choosing execution mode

`cx run`, `cx tool eval` and `cx repl` keep compilation as their default. Explicit
`--mode interpret` selects the self-contained execution components shipped with
CXC. It does not generate a native program as a fallback.

```text
cx run --mode interpret main.cpp
cx run --mode interpret --json main.cpp
cx run --mode interpret --entry calculate entry.cpp
cx run --mode interpret plain.c
cx run --mode interpret --entry add arguments.c -- i32:20 i32:22
cx run --mode interpret --argv --argv0 demo argv.c -- "two words" "" -flag
cx run --mode interpret --cwd ./work --max-steps 2000 main.cpp
cx tool eval --mode interpret "6 * 7"
cx repl --mode interpret
cx repl --mode interpret --json --script session.cxr
```

`run` passes a local C or C++ source, or the selected native application's full
same-language source set, through the real native CXC frontend's LowIR emission
stage, then executes that merged Program with `cxc-interpreter`. The entry
defaults to `main`; `--entry` supplies an exact LowIR symbol. C entries retain
their C names. A source entry with `extern "C"` is convenient for a named C++
function. `--bin` and `--example` retain their existing meaning as package
program selectors. `--entry` does not replace those selectors.

An ordinary `.c` file selects the C frontend with `-std=c23 -x c` by default.
A project's existing `[native]` fields `c-standard` and `gnu-c` select C90, C99,
C11, C17 or C23 and their GNU dialects. For example, `c-standard = 11` with
`gnu-c = true` selects `-std=gnu11 -x c`. The existing explicit `cxx-for-c = true`
instead selects C++ lowering for a `.c` source. `[package].cpp` controls the C++
dialect independently; it does not turn an ordinary C file into C++.

Without `--argv`, arguments after `--` are explicit scalar values for the selected function, such
as `i32:20 i32:22` for `int add(int left, int right)`. Available kinds are `i1`,
`i8`, `u8`, `i16`, `u16`, `i32`, `u32`, `i64`, `f32` and `f64`; integers use decimal
values and `i1` also accepts `true` or `false`. At most 256 values are accepted.
Integer range, finite floating values, parameter count and exact LowIR parameter
types are enforced before or during the real call. This is a function argument
interface; string arguments use the separate explicit mode below. The persistent
`eval`/`repl` scalar session keeps its separate expression interface.

`--argv` selects the supported C/C++ program entry `int main(int argc, char** argv)`
or an exact named entry with the same fixed LowIR `(i32, target ptr) -> i32`
signature. Values after `--` become ordinary byte strings, including empty,
space-containing, dash-prefixed and scalar-looking text. `argv[0]` defaults to the
selected source filename; `--argv0 TEXT` overrides it and requires `--argv`.
There can be at most 256 additional strings, so `argc` is one plus their count.
This mode does not combine with the typed scalar parameter interface.

The interpreter owns a writable NUL-terminated object for every string and a
target-width symbolic pointer array ending with a real null pointer at
`argv[argc]`. These objects consume the existing memory byte and object budgets.
Their lifetime covers startup, the program entry and finalizers; all are released
after success or failure and their addresses become stale. No host pointers,
environment-pointer array, external executable or foreign ABI values are
introduced. The supported target layouts have 4-byte or 8-byte pointers and
little-endian interpreter memory; unsupported entry signatures return a clear
error.

A project can choose its execution default and a self-contained source:

```toml
[package]
name = "interpreted-example"
cpp = 23

[toolchain]
compiler = "cxc"

[execution]
mode = "interpret"
source = "main.cpp"
entry = "main"
directory = "."

[execution.limits]
steps = 1000
depth = 16
memory = 65536
objects = 128
output = 1024
```

`cx run` consumes this configuration after normal project, target, feature and
conditional overlays. Explicit `--mode compile` selects the original build and
run path. `--mode interpret` overrides a compile default. An explicitly supplied
standalone file follows its CLI mode and does not inherit an unrelated project's
execution default.

The source in `[execution]` is relative to its package. A configured directory is
also relative to the package; `--cwd` is relative to the invocation directory.
Without either directory setting, execution retains the invocation directory.
Source paths passed to CXC are absolute, so changing cwd does not change the
selected source. The directory must already exist.

`--entry`, `--cwd`, `--max-steps`, `--max-depth`, `--max-memory`, `--max-objects`
and `--max-output` override only their corresponding configured fields. An
explicit zero budget remains zero. Source-run defaults are 1,000,000 interpreter
instructions, call depth 128, 16 MiB storage, 65,536 objects and 1 MiB output.
Existing platform sandbox and timeout handling wraps the complete source
interpretation process when requested.

An ordinary package can select its configured source or an existing named
program. A native source set may contain one to 256 same-language application
translation units; optional `execution.source` chooses the primary without
discarding the others. Supported native common/dev/per-file flags, defines and local include
directories go through the existing native option and path restrictions. Native
linking, target-specific native profiles, generators, precompilation, resources,
modules currently require compile mode. Multi-source per-file settings must be
identical across the selected source set. See [multi-source projects](interpreter/multi-source.md).
A
project dependency or FFI adapter is rejected rather than omitted from the
interpreted program. Pinned compiler/SDK compilation identities and Strict or
verified compilation results are not issued by this route. Cpp2 input uses its
existing built-in cppfront translation and the hosted Strict precondition before
the resulting C++ enters native LowIR emission; it does not use a Cpp2 LowIR parser.

The interpreter supports typed scalar execution, bounded local/global storage,
symbolic pointers, supported startup/finalizer metadata, and selected memory
helpers. Explicit host calls include `putchar`, `puts`, `getchar` and bounded
byte/line input and byte/string output imports. Owning memory-stream imports
operate on interpreter storage. `execution.limits.input` bounds shared program
input (16 MiB by default); JSON mode continues to reject program stdin.
Unsupported runtime calls return an explicit error. Arbitrary foreign
libraries, device execution, general thread/exception semantics and full C++
runtime coverage are unavailable at this stage.

`--json` source execution returns the component's `cxc.interpret.v1` result with
`mode: "interpret"`, typed value, the actual typed `arguments` and instruction count.
`argumentMode` distinguishes `typed-scalars` from `argv`; the latter adds `argc`
and the supplied `argv` strings, including the selected program name. The `argv`
field records the inputs rather than a post-execution memory snapshot. Program output is
kept in `stdout`, with exact bytes in `stdoutBytesHex`; partial output survives an
execution error. Program stdin is disabled in JSON mode. Non-JSON runs inherit
stdio. The returned integer is a value; successful interpretation exits zero.

`eval` and `repl` use the persistent scalar `cxc-repl` Session. They support
typed scalar variables, assignment, expressions, single-return-expression
functions and bounded recursion. Multiline input, `:vars`, `:functions`,
`:history [prefix]`, `:reset`, `:cancel` pending input, and `:quit` are available.
An explicit script reports any failed cell through a nonzero exit status.
Their `--json` form is JSONL: one `cxc.repl.v1` object per completed input/command.
This scalar REPL does not import a project, dependency, header or module and does
not provide `--type`. The existing compile mode remains available for those
compiler-backed interactions.

The CXC driver and its `cxc-interpreter`/`cxc-repl` components must come from the
selected local prefix. CX accepts an explicit absolute `CX_CXC` path; when it is
set, the scalar session also requires `cxc-repl` beside that compiler. An explicit
absolute `CX_CXC_REPL` selects a local REPL component. Otherwise installed prefix
candidates and the existing tool lookup are used. This route does not download
an execution engine or probe a compiler by running identification commands.

`examples/interpreter` contains the C++ project, named entry functions, ordinary
C input, typed function arguments, a translated Cpp2 input and a scalar session.
`examples/interpreter-c` contains a single-source native C project that uses the
existing C standard and define settings. These examples require the corresponding
real frontend and interpreter support; they do not expand the runtime subset.

Source-level invocation units are in `tests/interpreter_command.cpp`. Explicit
local CLI cases are in `tests/interpreter_cli.py`; CXC component cases are in
`CXC/dev/tests/interpreter_cli.py`. The implementation, fixtures and test sources
were written without compiling or executing programs/tests.
