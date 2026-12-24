# Editor Facts Normalization and Diagnostic Notifications

Implementation unit: `src/editor_facts.cpp` (declaring signatures in `src/editor_protocol.hpp`).

## `normalize_facts(const Json& input)`

- Validates top-level structure (`format == "cx-editor-facts/1"`, non-empty `provider`, optional `language` in `{"cpp", "cpp2", "python"}`) and enforces depth, node-count, string-length, and collection-size bounds via `cx::fail` with string error codes (`"editor.invalid_facts"`, `"editor.oversize_facts"`).
- Normalizes `file://` URIs and absolute Windows (`C:\...`, `\\server\share\...`) / POSIX (`/...`) paths into canonical `file://` URIs with percent-encoded spaces and dot-segment cleanup, without touching the filesystem or calling hash utilities.
- Preserves `provider`, `language`, `symbols`, `types` (`computed`, `declared`, `expected`, `cx`), `imports`, `pythonSearchPaths`, and explicit `sourceMaps` without scanning raw source text or synthesizing compiler/type semantics.
- Normalizes diagnostic records:
  - Standard LSP `range` diagnostics (UTF-16) are validated and placed in `documents[uri].diagnostics`.
  - Compatible CXC/CLI diagnostic records with `line`/`column` (0-based or explicit `oneBased` / `lineBase`) and explicit `columnEncoding` (`"utf-16"` or `"byte"`) are converted immediately when `"utf-16"`, or preserved in `documents[uri].pendingDiagnostics` when `"byte"` so `diagnostic_notifications` can resolve offsets against matching `Session` document text.
  - Unmappable diagnostics (missing `range` or `line`/`column`, missing/unsupported `columnEncoding`, or top-level records without an absolute/URI file) are omitted and recorded under `limitations`.

## `diagnostic_notifications(Session& session, const string& uri)`

- Returns a JSON array containing a single `textDocument/publishDiagnostics` JSON-RPC notification using the explicit `uri` and the matching `Session.documents` integer `version` when present.
- Emits an empty `diagnostics` array (clearing notification) when no facts apply or when the target document is stale (`stale`/`dirty` flags or differing `Session` vs facts `version`).
- Resolves `pendingDiagnostics` with `columnEncoding == "byte"` using `Session.documents` text via `position_offset` and `offset_position`; omits records with missing text or out-of-range positions and records limitation entries in `session.facts["limitations"]`.
- Projects generated-file diagnostics through explicit Cpp2 `sourceMaps` using the tightest exact containing `generatedRange` mapped to its paired `originalRange` (without approximate column arithmetic), omitting unmappable diagnostics or generated-file `relatedInformation` locations with limitation metadata.
- Bounds the emitted diagnostic array to `kMaxEmittedDiagnostics` (2048) per notification.
