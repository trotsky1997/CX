# Editor TSP Implementation (`cx::editor::tsp_request`)

## Overview

`src/editor_tsp.cpp` implements `cx::editor::tsp_request(Session&, const string& method, const Json& params)` for read-only, provider-supplied editor facts (`cx-editor-facts/1`).

It implements the query transport profile for Pylance Type Server Protocol (TSP) version `0.4.1` without executing Python or advertising multi-connection capabilities. Explicit local module roots can additionally resolve real `.py`/`.pyi` paths using filesystem metadata; no source is executed. The [Python record provider](editor-tsp-python-records.md) documents the normal input and response graph contract.

## Supported Methods

| Method | Behaviour |
| --- | --- |
| `typeServer/getSupportedProtocolVersion` | Validates null/empty params and returns `"0.4.1"`. |
| `typeServer/getSnapshot` | Validates null/empty params and returns `session.snapshot`. |
| `typeServer/getPythonSearchPaths` | Validates `fromUri` (and optional `snapshot`), checks language and facts integrity, and returns explicit facts or configured local search roots, otherwise `null`. |
| `typeServer/resolveImport` | Validates `snapshot`, `sourceUri`, and `moduleDescriptor`; explicit import mappings take priority, then explicitly configured local regular-package/module paths. |
| `typeServer/getComputedType` | Validates `snapshot` and `arg` (`Node` or nested `Declaration`), then returns the matching supplied type; a Python record reference is materialized into an owning TSP graph. |
| `typeServer/getDeclaredType` | Same as above, using `types[].declared`. |
| `typeServer/getExpectedType` | Same as above (also accepts `node` if `arg` is absent), using `types[].expected`. |

Unknown methods raise `RpcFault(-32601, ...)`.

## Snapshot, Version, and Language Policy

- **Stale / Mismatched Facts (`-32802`)**:
  - Any requested `snapshot` not equal to `session.snapshot` throws `RpcFault(-32802, ...)` with `snapshot` and `currentSnapshot` in `data`.
  - If `facts.format` is present and not `"cx-editor-facts/1"`, or `facts.snapshot` / `facts.documents[uri].snapshot` differs from `session.snapshot`, `-32802` is raised.
  - If `session.documents[uri]` is marked `edited: true` or its integer `version` differs from `facts.documents[uri].version`, `-32802` is raised so edited source never receives stale type analysis.
- **Parameter Bounds (`-32602`)**:
  - Strings (`fromUri`, `sourceUri`, `uri`, `nameParts[]`) reject control characters and length bounds.
  - `leadingDots` and `nameParts` counts are bounded; nested `arg` traversal (`node` / `declaration`) is depth-bounded.
  - Negative or non-integer snapshots, positions, or inverted ranges (`end < start`) raise `RpcFault(-32602, ...)`.
- **C++ / Cpp2 Policy**:
  - When document or facts language is `cpp`, `cpp2`, `c++`, or `c`, `getPythonSearchPaths` and `resolveImport` raise `RpcFault(-32601, ...)` as explicitly unsupported Python-only operations.
  - `getComputedType`, `getDeclaredType`, and `getExpectedType` return `null` rather than fabricating Python type shapes from `types[].cx` (CX-specific type queries belong in `cx/type` via `agent_request`).

## Limitations

- This source deliverable was authored headless and is **uncompiled and untested**.
- Multi-connection TSP control and other optional `typeServer/*` methods outside the listed set are not implemented.
