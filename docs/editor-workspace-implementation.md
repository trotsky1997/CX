# Editor Workspace and UTF-16 Position Implementation

> Status: Source delivered uncompiled and untested.

## Implemented Symbols (`src/editor_workspace.cpp`)

All symbols live in `namespace cx::editor` as declared in `src/editor_protocol.hpp`:

- `std::size_t position_offset(const string& text, const Json& position)`
- `Json offset_position(const string& text, std::size_t byte_offset)`
- `Json workspace_operation(Session& session, const string& operation, const Json& params)`

## UTF-8, UTF-16, and Line Ending Semantics

- Full-string RFC 3629 UTF-8 validation is performed on both `position_offset` and `offset_position`, rejecting overlong encodings, UTF-16 surrogate code points (`U+D800..U+DFFF`), values above `U+10FFFF`, truncated sequences, and stray continuation bytes with `RpcFault(-32602, ...)`.
- Astral code points (`> U+FFFF`) advance the line UTF-16 character offset by `2`. Addressing the middle of a surrogate pair in `position_offset`, or addressing an interior UTF-8 byte in `offset_position`, throws `RpcFault(-32602, ...)`.
- Line terminators `\r\n`, `\n`, and standalone `\r` are treated as single line breaks and are excluded from line character counts; splitting `\r\n` in `offset_position` throws `RpcFault(-32602, ...)`.
- End-of-document positions (including a trailing empty line after a final `\n` or `\r\n`) are handled consistently in both directions.

## `workspace_operation` Supported Methods

`workspace_operation` handles canonical LSP workspace/document lifecycle methods without owning `Session::initialized` or `Session::shutdown` (which belong to `lsp_message`), returning `Json` results without a JSON-RPC envelope (and throwing `RpcFault(-32601, ...)` for unsupported operations):

1. `initialize`: Records `client_capabilities`, merges `initializationOptions` into `configuration`, converts `rootUri` (including Windows drive letters and `%20`/`%3A` percent-encoding) or `workspaceFolders` or `rootPath` to `session.root`, advances `session.snapshot`, and returns `InitializeResult` with `positionEncoding: "utf-16"`, incremental `textDocumentSync`, `workspace.workspaceFolders`, and only the feature capabilities actually present in `session.facts`.
2. `textDocument/didOpen`: Validates UTF-8 and document limits, stores `{uri, languageId, version, text}` in `session.documents[uri]`, invalidates stale `facts.documents` entries for that URI on version mismatch, and advances `session.snapshot`.
3. `textDocument/didChange`: Enforces monotonic version increase and applies ordered full or incremental `contentChanges` atomically (rejecting invalid ranges or range ordering `start > end`), invalidates stale `facts.documents` entries on version mismatch (or text change on unversioned entries) without touching unrelated documents, and advances `session.snapshot`.
4. `textDocument/didClose`: Removes the open document from `session.documents` and advances `session.snapshot`.
5. `textDocument/didSave`: Validates document open state and optional `text` (updating text, invalidating stale facts, and advancing `session.snapshot` if text changed).
6. `workspace/didChangeConfiguration`: Deep-merges `settings` into `session.configuration`, validates document cap overrides, and advances `session.snapshot` when configuration changes.
7. `workspace/didChangeWorkspaceFolders`: Applies `event.removed` and `event.added` using normalized URI matching, updates `session.configuration["workspaceFolders"]` and `session.root`, and advances `session.snapshot` when folders or root change.

## Document Caps Configuration

Defaults (`1024` documents, `16 MiB` per document, `64 MiB` total open document bytes) may be overridden in `session.configuration` (top-level or under `limits`, `editor`, or `cx`) via `maxDocuments`/`max_documents`, `maxDocumentBytes`/`max_document_bytes`, and `maxTotalDocumentBytes`/`maxTotalBytes`/`max_total_document_bytes`/`max_total_bytes`.
