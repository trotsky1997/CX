# Explicit hierarchy facts and shared local tools

CXLSP accepts the normal `cx/updateFacts` and `cx/updateCxcFacts` routes. A
`cx-editor-facts/1` document may declare callable symbols with stable `symbolId`
and exact UTF-16 `range`/`selectionRange`, plus `calls` entries containing
`callerId`, `calleeId` and the actual call-site `range`. These fields drive
`textDocument/prepareCallHierarchy`, `callHierarchy/incomingCalls` and
`callHierarchy/outgoingCalls`. Names and ordinary references do not create call
edges. IDs must be unambiguous across the imported snapshot.

Type hierarchy entries live in the same document's `types` array and carry a
nonempty `name`, an explicit `identity` (or `typeId`, `id`, `usr`), exact `range`
and optional `supertypes` identity references. They drive
`textDocument/prepareTypeHierarchy`, `typeHierarchy/supertypes` and
`typeHierarchy/subtypes`. CXC reports containing only source points and type
spelling do not establish inheritance. Missing evidence produces an empty
hierarchy. The source must remain open at the imported version and snapshot;
old hierarchy items are rejected after document or context changes.

`textDocument/semanticTokens/full` stores a bounded per-session result.
`textDocument/semanticTokens/full/delta` accepts its `previousResultId` and
returns actual token edits, or a full response when that result is unavailable.
The old result can span a normal document edit. Closing the document removes
its cached results; context changes and shutdown clear the session cache.

Explicit `cx-lint-typed-facts/1` reports are also accepted by
`cx/updateCxcFacts`, with the same explicit current `documents` and `snapshot`
bindings. CLI `cxlint --typed-facts` and normal `cx lint --typed-facts` imports consume the same
rules. Four lifetime kinds are available:

| kind | exact byte span | required semantic booleans |
| --- | --- | --- |
| `use-after-move` | `use` | `objectWasMoved`, `useIsAfterMove` |
| `dangling-reference-return` | `returnExpression` | `returnsReference`, `refersToLocalStorage`, `storageDiesAtReturn` |
| `redundant-move-temporary` | `expression`, `removableMove` | `expressionIsTemporary`, `moveIsRedundant`, `removalPreservesSemantics` |
| `discarded-owning-resource` | `expression` | `ownsResource`, `resultIsDiscarded`, `destructionLosesResource` |

Each span is `{ "offset": 0, "length": 5 }`; each record supplies its explicit
matching `path`. Optional names are `objectName` or `resourceType`. No ownership
or move proof is inferred from tokens. Missing proof is reported as an import
error; a false semantic condition produces no corresponding finding. The rule
IDs are `cx.<kind>` and existing `cxlsp.lint.rules` selection applies. Return of
dying storage has error severity; the other three have warning severity. The
redundant-move rule offers an edit only with an exact supplied removable span
and `removalPreservesSemantics=true`.

CXFMT recognizes `.json` and `cxfmt --language json`, including the current
unsaved JSON buffer through normal CXLSP formatting. It parses JSON syntax and
changes whitespace gaps while preserving key order, duplicate keys, numeric
lexemes and string escape spelling. Invalid JSON returns its real syntax byte
location with no edits. TOML and JSON use native CXFMT even when the explicit
clang-format compatibility backend is selected; per-file reports name the
actual backend. C++ lexical lint rules do not consume JSON documents.
