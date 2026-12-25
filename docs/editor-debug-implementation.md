# CX Editor Debug Configuration Provider (`cx-debug-configuration/1`)

> **Status**: Implementation source (`src/editor_debug.cpp`) is provided uncompiled and untested.

## Overview

`cx::editor::debug_configuration(Session&, const Json& params)` is a pure, non-I/O project debugger configuration provider returning a `cx-debug-configuration/1` descriptor.

It produces:
1. An external DAP adapter launch specification (`adapter`).
2. DAP `initialize` request arguments (`initializeArguments`).
3. Typed DAP `launch` or `attach` request arguments (`requestArguments`).
4. Normalized artifact paths/URIs (`artifacts`) and source/Cpp2 mapping metadata (`sourceMapping`).

## Separation of Responsibilities (`cx ide dap` vs. Debug Features)

- **Configuration only**: `debug_configuration` never spawns processes, never attaches to PIDs, never reads files from disk, never scans `PATH`, and never fabricates DAP events (`stopped`, `stackTrace`, `variables`, `terminated`, etc.).
- **Launching an adapter is distinct from all debug features**: Existing `cx ide dap` tooling can consume the returned external `adapter` launch spec (`program`, `args`, `transport: "stdio"`, `wireFormat: "dap-content-length"`) to start an external DAP adapter process over `Content-Length` framed stdio, then send `initializeArguments` and `requestArguments`.
- **Delegated capabilities**: `capabilities.delegatedToAdapter` is `true` and `capabilities.adapterCapabilities` is `null`. All debug capabilities (breakpoints, stepping, disassembly, evaluation, exception filters, etc.) come strictly from the actual external adapter's `initialize` response.

## Supported Backends and Adapter Selection

Supported `backend` values: `"gdb"`, `"lldb"`, `"msvc"`.

| Backend | Default Adapter Program (when unconfigured) | Default Adapter Args | DAP `adapterID` |
| --- | --- | --- | --- |
| `gdb` | `"gdb"` | `["--interpreter=dap"]` | `"gdb"` |
| `lldb` | `"lldb-dap"` | `[]` | `"lldb"` |
| `msvc` | `null` (`source: "unconfigured-external"`) | `[]` | `"cppvsdbg"` |

- No blind `PATH` or registry lookup is performed.
- When `adapterProgram` (or `adapter.program`) is explicitly configured, `adapter.explicitlyConfigured` is `true` and `adapter.source` is `"explicit"`. Path-like values or `file://` URIs are lexically normalized; bare command names are preserved verbatim.
- When `backend == "msvc"` and no explicit adapter program is configured, `adapter.program` is `null` so external launchers (`cx ide dap`) know an explicit MSVC-compatible DAP adapter binary must be supplied before launching.

## Configuration Schema and Profile Merging

Layers are merged in precedence order: `session.configuration.debug` defaults -> selected profile (`session.configuration.debug.profiles[name]` or `defaultProfile`) -> `params`.

### Allowed Parameters
- `profile` (`string`, `params` only): Named profile from `session.configuration.debug.profiles`.
- `name` (`string`): Display name for the configuration.
- `backend` (`"gdb" | "lldb" | "msvc"`): Required unless inherited from profile/defaults.
- `request` (`"launch" | "attach"`): Defaults to `"launch"`.
- `program` (`string`): Target executable path or `file://` URI. Required for `"launch"`.
- `processId` (`integer > 0`): Target PID. Required for `"attach"`; rejected for `"launch"`. Never invented.
- `args` / `argv` (`string[]`): Launch arguments (mutually exclusive in one layer; rejected on `"attach"`).
- `cwd` (`string`): Working directory path or `file://` URI (defaults to `session.root`).
- `env` (`object<string, string>`): Typed environment map (keys non-empty without `'='`, merged across layers).
- `sourceMap` (`object<string, string>`): Prefix remapping map (merged across layers).
- `pdb` (`string`): Primary PDB file path or `file://` URI.
- `pdbDirs` / `symbolSearchPath` (`string[]`): PDB/symbol search directories (mutually exclusive in one layer).
- `moduleDirs` / `additionalSOLibSearchPath` (`string[]`): Shared library / module search directories (mutually exclusive in one layer).
- `stopOnEntry` (`boolean`): Initial entry stop flag (also sets `stopAtBeginningOfMainSubprogram` for `gdb` launch).
- `adapterProgram` (`string`) & `adapterArgs` (`string[]`), or `adapter` (`{ program?: string, args?: string[] }`).
- `cpp2Maps` / `sourceMaps` (`object[]`): Cpp2 source map entries (`source`/`sourcePath`/`sourceUri`/`cpp2`, `generated`/`generatedPath`/`generatedUri`/`cpp`, optional `unit`, `module`, `mappings`).

### Validation & Error Codes
All validation errors call `cx::fail(code, message)` with string error codes:
- `cx.editor.debug.invalid_params`: Non-object input, wrong field types, blank required strings, non-positive `processId`, or NUL bytes.
- `cx.editor.debug.input_too_large`: Input exceeds nesting depth (16), total JSON nodes (4096), string length (32768), or collection limits.
- `cx.editor.debug.unknown_key`: Any unrecognized key in `params`, `session.configuration.debug`, profiles, `adapter`, or `cpp2Maps` items.
- `cx.editor.debug.conflicting_keys`: Conflicting aliases in one layer or invalid `launch`/`attach` combinations.
- `cx.editor.debug.unknown_profile`: Requested profile not found.
- `cx.editor.debug.missing_backend` / `cx.editor.debug.unknown_backend`: Missing or unsupported backend.
- `cx.editor.debug.invalid_request`: Request is not `"launch"` or `"attach"`.
- `cx.editor.debug.missing_program` / `cx.editor.debug.missing_process_id`: Missing target executable on launch or missing positive PID on attach.
- `cx.editor.debug.invalid_uri`: Malformed `file://` URI, invalid percent-encoding, or unsupported URI scheme.

## Windows Paths, URIs, and Cpp2 Map Metadata

- Lexical path/URI conversion supports Windows drive paths (`C:\...`), UNC paths (`\\server\share\...`), POSIX paths (`/usr/...`), and `file://` URIs with percent-encoded spaces and drive colons (`file:///C:/My%20App/app.exe`), without touching the filesystem.
- Relative paths resolve lexically against `cwd` (or `session.root`).
- `cpp2Maps` entries from `params`/profiles and `session.facts.sourceMaps` are normalized into `sourceMapping.cpp2Maps` with derived `sourceUri`/`generatedUri` where paths are absolute, without reading `.cpp2` or `.cpp` files.
# Current default: CXDAP / CXDBG

The local owned-launch service is now the default. See
[CXDAP and CXDBG local service](cxdap-cxdbg-local.md) for the actual component,
stdio/terminal paths, stage capabilities, and source-only tests. The external
adapter configuration details below remain applicable to explicitly selected
compatibility backends.

