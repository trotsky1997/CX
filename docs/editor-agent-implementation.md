# CX Editor Agent Read-Only Query Implementation

`cx::editor::agent_request` in `src/editor_agent.cpp` exposes read-only JSON-RPC workspace query extensions over the active `cx::editor::Session`.

## Supported Methods

1. `cx/capabilities`
   - Reports read-only status (`readOnly: true`, `mutating: false`, `subprocessExecution: false`), supported `cx/*` methods, filtering limits (`defaultLimit: 100`, `maxLimit: 500`), session state, provenance, and observed counts from `session.facts`.
   - Keeps CXC extension type capabilities (`cxTypeExtension`, `cxTypeField: "cx"`) separate from official TSP Python type fields and explicitly sets `synthesizesTypes: false` and `officialPythonTypeSynthesis: false`.

2. `cx/snapshot`
   - Returns `snapshot`, `initialized`, `shutdown`, `exit`, `root` (via `cx::u8(session.root)`), `provenance` (`format`, `provider`, `language`, `snapshot`), aggregate counts across `session.documents` and `session.facts.documents`, and a bounded, sorted `documents` summary list with `total`, `returned`, `offset`, `limit`, and `truncated`.
   - Supports optional `uri`, `includeDocuments` (default `true`), `offset`, and `limit`.

3. `cx/symbols`
   - Queries `session.facts.documents[uri].symbols` in deterministic URI order while preserving `provenance`, `version`, `documentVersion`, `factsVersion`, and `language`.
   - Supports `uri`, `uriPrefix`, `query`, `matchMode` (`"prefix"` default or `"exact"`), `caseSensitive` (default `true`), `kind` (integer or array of integers), `includeDetails` (default `false`), `offset`, `limit`, and optional `snapshot` staleness check (`-32802`).
   - Returns bounded items with `total`, `returned`, `offset`, `limit`, and `truncated`.

4. `cx/diagnostics`
   - Queries `session.facts.documents[uri].diagnostics` in deterministic URI order while preserving `provenance`, `version`, `documentVersion`, `factsVersion`, and `language`.
   - Supports `uri`, `uriPrefix`, `severity` (integer `1..4`, severity name, or array), `source` (exact), `code` (string/integer exact), `query` / `message` with `matchMode` (`"prefix"` default or `"exact"`) and `caseSensitive`, `offset`, `limit`, and optional `snapshot` staleness check (`-32802`).
   - Returns bounded items with `total`, `returned`, `offset`, `limit`, and `truncated`.

5. `cx/type`
   - Queries `session.facts.documents[uri].types` by `uri` (from `uri`, `textDocument.uri`, or `node.uri`) and `range` (or `node.range` / `position`).
   - Defaults to exact range matching when `range` is supplied (`rangeMatch: "exact"`), or narrowest enclosing range when `position` or `rangeMatch: "narrowest"` is supplied.
   - Returns verbatim `cx` (`types[].cx`) and any provider-supplied `computed`, `declared`, or `expected` fields without synthesizing official Python type shapes or C++ semantics; missing fields are `null`.

6. `cx/configPatterns`
   - Returns schema field hints for `sources` and `exclude` (`literal` and `regex` pattern forms), UTF-8 byte semantics (`cx::u8(Path)`, `cx::path(string)`, `'/'` separator normalization, UTF-8 byte patterns vs LSP/TSP zero-based UTF-16 positions), and any raw `sources`/`exclude` entries present in `session.configuration`.
   - Does not read or process source files and does not compile or execute regular expressions.

7. `cx/debugConfiguration`
   - Delegates directly to `cx::editor::debug_configuration(Session&, const Json&)`.

## Error Handling & Limitations

- Unsupported or mutating methods throw `RpcFault(-32601, ...)`.
- Invalid parameter types, invalid ranges/positions, or regex filter requests (`regex` or `matchMode: "regex"`) throw `RpcFault(-32602, ...)`.
- Requests specifying a `snapshot` that differs from `session.snapshot` throw `RpcFault(-32802, ...)`.
- No `<regex>` dependency, no filesystem scanning, no subprocess launching, and no hash utilities are used.
- Source is uncompiled and untested.
