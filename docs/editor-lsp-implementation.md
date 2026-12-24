# Editor LSP Message Dispatcher (`lsp_message`)

## Overview
`cx::editor::lsp_message` in `src/editor_lsp.cpp` implements the JSON-RPC 2.0 request and notification dispatcher sharing `cx::editor::Session` across standard LSP, Pylance Type Server Protocol (`typeServer/*`), and CX extensions (`cx/*`). It always returns a JSON array of zero or more outbound JSON-RPC 2.0 messages.

## Envelope and Error Handling
- Validates JSON-RPC 2.0 object structure, `jsonrpc == "2.0"`, string non-empty `method`, structured/null `params`, and `id` types (`string`, integer, or `null`).
- Preserves request `id` on all responses and returns no response for notifications (messages without `id`).
- Emits typed JSON-RPC/LSP error codes: `-32700` (parse error), `-32600` (invalid request / lifecycle violations), `-32601` (method not found), `-32602` (invalid params), `-32603` (internal error), `-32002` (server not initialized), `-32800` (cancelled request), plus any `RpcFault` code (such as `-32802` stale snapshot from `tsp_request`).
- Preserves `RpcFault::data` while sanitizing non-`RpcFault` exceptions so raw input payloads are never echoed.

## Lifecycle and Cancellation
- Enforces `initialize` -> `initialized` -> `shutdown` -> `exit` ordering on `Session` flags.
- Converts `workspaceFolders[0].uri`, `rootUri`, or `rootPath` into `Session::root` when unset, handling Windows drive letters, percent-encoded spaces/colons, and UNC `file://` URIs.
- Handles `$/cancelRequest` cooperatively via `Session::cancelled` (keyed by canonical `id.dump()`), returning `-32800` if a matching pending request arrives later.

## Routing and Capabilities
- `textDocument/didOpen`, `textDocument/didChange`, `textDocument/didClose`, `textDocument/didSave`, and `workspace/didChangeConfiguration` dispatch to `workspace_operation`. When `Session::snapshot` advances, outbound `diagnostic_notifications` (when a document URI is present) and `typeServer/snapshotChanged` (`{"old": ..., "new": ...}`) are appended.
- `typeServer/*` requests dispatch to `tsp_request`.
- `cx/*` messages dispatch to `agent_request`.
- Remaining `textDocument/*` and `workspace/*` requests dispatch to `lsp_features`.
- `initialize` advertises only capabilities backed by `Session::facts`, keeping `experimental.typeServer` (protocol version `0.4.1` for Python-shaped facts) separate from `experimental.cx` (`cx/type` for `cpp`/`cpp2` and `types[].cx`).

## Limitations
- Source is uncompiled and untested.
- Cancellation is cooperative across queued messages and does not preempt an in-flight synchronous handler.
- Pull/push behavior depends on sibling implementations of `workspace_operation`, `lsp_features`, `tsp_request`, `diagnostic_notifications`, and `agent_request`.
# Current default: CXLSP

The default local source model, native formatting/lint hooks, component entry,
and editor clients are described in [CXLSP local service](cxlsp-local-service.md).
The provider-fact dispatcher described below remains a shared consumption path.

