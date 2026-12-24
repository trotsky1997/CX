# CX Editor Features Implementation (`lsp_features`)

## Provider-Facts Scope

`cx::editor::lsp_features(Session&, const string& method, const Json& params)` in `src/editor_features.cpp` implements LSP feature queries strictly over explicit `cx-editor-facts/1` provider facts stored in `Session::facts` alongside open document metadata in `Session::documents`.

Key invariants:

- **No fabricated compiler semantics:** `lsp_features` never invokes a compiler, runs regex or heuristic C++ source parsing, or synthesizes missing types/definitions/references/completions/edits.
- **No side effects:** Functions are pure queries over `Session` and never read or modify files on disk.
- **No existing hash utilities called:** All URI normalization and deduplication use direct string comparisons and `std::set`.

## URI Resolution and Version Staleness

- **Windows & cross-platform URI normalization:** Lookup against `Session::documents` and `Session::facts["documents"]` normalizes `file://` schemes, optional `localhost` authority, percent-decoding (`%3A`, `%20`, etc.), backslashes, and Windows drive-letter casing (`c:` vs `C:`), while preserving the open document's original URI in responses and edits.
- **Version matching:**
  - If a document is open in `Session::documents` and `Session::facts["documents"]` has an integer `version` that differs from the open document's `version` (or from `params["textDocument"]["version"]`), `lsp_features` throws `RpcFault(-32802, ...)`.
  - Unopened file facts (no entry in `Session::documents`) remain queryable when request version does not conflict.
  - In `workspace/symbol`, open documents whose facts have a mismatched version are skipped rather than returning stale symbols.
  - Missing facts for a URI return valid LSP null/empty results (`[]`, `null`, `{isIncomplete: false, items: []}`, or `{kind: "full", items: []}`).

## Position Selection and Overload Disambiguation

- Symbol trees (`symbols[]` and nested `children[]`) are traversed recursively.
- Containment prefers strict position containment (`start <= pos < end`, or `pos == start` for zero-width ranges) over end-boundary matches, then chooses the smallest containing `range` (breaking ties using `selectionRange`).
- If multiple overloaded symbols share the exact same smallest `range` and `selectionRange`:
  - Explicit boolean disambiguation flags (`selected`, `primary`, `active`, `preferred`) narrow candidates when present.
  - Read-only queries (`definition`, `declaration`, `references`, `hover`, `completion`, `signatureHelp`) aggregate deduplicated candidates.
  - `prepareRename` and `rename` reject ambiguous distinct symbol identities by returning `null`.

## Supported LSP Methods

| Method | Fact Source | Missing-Facts Result |
| --- | --- | --- |
| `textDocument/documentSymbol` | `documents[uri].symbols` (`DocumentSymbol[]` or `SymbolInformation[]` if `hierarchicalDocumentSymbolSupport == false`) | `[]` |
| `workspace/symbol` | Non-stale `documents[*].symbols` filtered by case-insensitive `query` | `[]` |
| `textDocument/hover` | `symbol.hover` | `null` |
| `textDocument/definition` | `symbol.definition` | `[]` |
| `textDocument/declaration` | `symbol.declaration` | `[]` |
| `textDocument/references` | `symbol.references` (with `context.includeDeclaration` handling) | `[]` |
| `textDocument/completion` | `symbol.completion`, `documents[uri].completions` | `{isIncomplete: false, items: []}` |
| `textDocument/signatureHelp` | `symbol.signature` | `null` |
| `textDocument/prepareRename` | Smallest matching symbol identifier range with explicit `references`/`definition`/`declaration` locations | `null` |
| `textDocument/rename` | Explicit `references`/`definition`/`declaration` locations (plus symbol `selectionRange`) for same identity only | `null` |
| `textDocument/diagnostic` | `documents[uri].diagnostics` | `{kind: "full", items: []}` |
| `textDocument/formatting`, `textDocument/rangeFormatting` | Explicit `formatting` / `formattingEdits` / `edits` / `rangeFormatting` in facts | `RpcFault(-32601)` if absent across facts; `[]` if absent for URI |
| `textDocument/codeAction` | Explicit `codeActions` / `codeAction` carrying valid `WorkspaceEdit`s | `RpcFault(-32601)` if absent across facts; `[]` if absent for URI |

Unsupported method names throw `RpcFault(-32601, ...)`.

## Output Limits and Rename Safety

- **Output limits:** `workspace/symbol` (default `200`), `textDocument/references` (default `200`), and `textDocument/completion` (default `100`, setting `isIncomplete: true` when truncated) honor `params["limit"]` and `Session::configuration` (`limits.*` or top-level limit keys). Negative limits raise `RpcFault(-32602, ...)`.\n- **Rename safety:**
  - Requires a current matching symbol range (`selectionRange` when present, else `range`) and explicit location evidence (`references`/`definition`/`declaration`); never performs same-name global text replacement.
  - Verifies every target URI referenced by rename edits is not stale if open in `Session::documents`.
  - Emits `WorkspaceEdit.documentChanges` carrying each target document's current original `uri` and `version` (or `null` when unversioned/unopened), falling back to `WorkspaceEdit.changes` only when `client_capabilities.workspace.workspaceEdit.documentChanges` is explicitly `false`.

## Limitations

- Source is uncompiled and untested in this headless implementation deliverable; compilation and test execution depend on parent workspace integration with `src/editor_protocol.hpp` and `cx.hpp`.
