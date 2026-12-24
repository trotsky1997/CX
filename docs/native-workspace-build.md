# Native CX workspace build

`tools/build_workspace.py` is the maintainer entry point for a single native
workspace build. It delegates compilation to the native `cx build` command;
CMake is not part of the daily build path. The script does not bootstrap CXC or
build GNU/upstream compiler prerequisites. Keep those seed and third-party
steps explicit in their existing bootstrap workflows.

## Plan a build

From any directory, provide the workspace source root, output directory, and
both executable paths:

```text
python tools/build_workspace.py --cx PATH/TO/cx --cxc PATH/TO/cxc --source PATH/TO/workspace --out PATH/TO/build
```

Plan mode prints the actual argv as a shell-escaped command and does not launch
the compiler. The default package is selected by the workspace manifest. Add
`--package NAME` to select a workspace package, or `--release` to request the
release profile. The project's `cx.toml` remains the source of compiler and
linker flags; the maintainer script does not override or relax them.

## Execute a build

Append `--execute` to run the same command with the workspace root as the
process working directory. The selected CXC executable is passed to `cx` via
the `CX_CXC` environment variable. The script emits one JSON object containing
status, exit code, command, source and output directory. If `cx` writes a JSON
result to standard output, that result is retained under `result`; output paths
are copied from explicitly reported `output`, `outputs`, `artifact`, or
`artifacts` fields when present. Non-JSON standard output and standard error
are preserved as text fields.

The script reports the native command's result. It does not calculate or
verify hashes, compare generations, validate an inventory, or create a
baseline. Its scope is one workspace build invocation, not compiler
self-hosting or upstream toolchain bootstrap.