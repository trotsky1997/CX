# MSVC project debug configuration

The `cx::msvc::debug_configuration(toolchain, target)` implementation returns a `cx-msvc-debug/1` JSON document containing one VS Code launch configuration, the requested adapter requirement, source mappings, symbol metadata, and an artifact policy statement.

The target must declare `program` and an explicit `debugger`: `msvc` or `cppvsdbg` selects the VS Code `cppvsdbg` adapter, `lldb` or `codelldb` selects LLDB, and `gdb` selects GDB through the C/C++ adapter. Optional fields are `name`, `cwd`, `architecture`, `args` (an array of strings), `environment` (string-valued object), `sourceMap` (source-prefix to local-path object), and `pdb`. Architecture defaults to the toolchain target and then `x64`; accepted values are `x86`, `x64`, `arm`, and `arm64`.

No path is checked, no process is launched, and no host environment is changed. The configuration preserves arguments as an array. Adapter records identify an installation requirement and licensing or redistribution boundary; they do not claim an adapter is installed or operational. GDB/LLDB compatibility with PDB files is reported only when the supplied toolchain declares `capabilities.gdbPdb` or `capabilities.lldbPdb`; otherwise compatibility is unspecified.

The current output describes source mapping metadata in a stable array of `{from, to}` entries and includes it in the configuration as `sourceMap`. PDB paths are emitted as `symbolSearchPath` for the MSVC adapter. The implementation is source only and was not compiled or tested.