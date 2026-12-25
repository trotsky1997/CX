# Current-buffer type snapshots and hints

The CXLSP extension `cx/typeSnapshot` takes:

```json
{
  "textDocument": {"uri":"file:///local/project/main.cpp","version":3},
  "snapshot":7,
  "range":{"start":{"line":0,"character":5},"end":{"line":0,"character":10}}
}
```

The result owns `declaredType`, `computedType`, `expectedType` and
`declarations`, alongside its `snapshot`, `uri` and `status`. `ok` means an
explicit matching type description is present; missing fields remain null.
`typeAmbiguous` means multiple explicit current CXC report-local observations
of the same exact range disagree for at least one role. The result contains
`ambiguousTypes` listing only the affected `declaredType`, `computedType` or
`expectedType` fields, which remain null; other observed roles are retained.
Identical owning observations are not a conflict; different report-local
identities are not collapsed merely because their type spellings match.
For exact Cpp2 source mappings, CXTSP applies the same field-local ambiguity
when distinct generated observations map to the requested original role.
An independent mapped role remains available; single-role CXTSP type
requests continue to report conflicting mappings as an explicit error.
`typeAbsent` means no exact-range type was supplied. `staleSnapshot` means the
requested snapshot or the source-bound imported facts no longer match. Invalid
or out-of-buffer ranges return a parameter error. Ranges use LSP UTF-16, and an
actual compiler point is queried as a zero-width range at that point. A point
does not establish a wider expression or identifier extent.

The method consumes current normalized `types` observations from CXC as well
as explicitly supplied `nodes`/`declarations`. It is an advertised CX extension;
the existing Python TSP methods retain their separate type representation.

Normal `textDocument/inlayHint` also consumes explicit `autoTypes` entries
containing `range` and `type`, and `calls[].arguments` with an exact `range` and
`parameterName` or an index into `calls[].parameters[].name`. These are provider
facts, not name guesses. Parameter hints do not establish call hierarchy edges.
The previous native `computed` type observations remain supported. All session
hints require the matching open document version and compiler snapshot. Hint
positions and labels are deduplicated; point-only types produce no extent hint.

CXFMT recognizes `.md`/`.markdown` and `cxfmt --language markdown`. Supported
fences are `c`, `cpp`/`c++`, `cpp2`, `toml`, `json` and `capnp`, with backtick or
tilde delimiters. Only the fence bodies are replaced. Prose, delimiters and
unsupported languages retain their original bytes, and unsupported languages
produce a nonfatal diagnostic. Range formatting only returns complete body
edits contained in the requested lines. A syntax error in a supported block
returns the actual document-relative location and leaves the public formatting
result unchanged. The closing delimiter retains its own line, including when
standalone-source final-newline formatting is disabled.

Normal document links combine `documents[uri].links` provider facts with the
existing include/import graph of current open buffers. Each provider link has
an exact UTF-16 `range` and may carry a local `file:` target URI, `tooltip`, or
`targetKey`. A deferred key resolves only through that document's explicit
`linkTargets` object. `documentLink/resolve` checks the original version and
snapshot before returning the real target. Missing targets remain unavailable;
the server never opens the target, follows remote file shares or executes a URI
scheme. Source graph links retain their candidate/unknown-preprocessing status.
Distinct explicit targets at the same range remain separate.

Workspace search retains its normal query matching and bounds. Explicit symbols
with `identity: {provider,id}` or a report-scoped `symbolId` receive opaque
snapshot/version/declaration-path data. Clients advertising
`workspace.symbol.resolveSupport.properties=["location.range"]` can receive a
URI-only location and resolve it through `workspaceSymbol/resolve`. Other
clients keep full locations. Same-name overloads resolve by the supplied
identity and exact declaration path, and old snapshots fail explicitly. Local
lexical symbols retain complete locations without invented compiler identities.

`workspace/diagnostic` pulls from the same structured diagnostics as document
requests and notifications. Its scope is the current open buffers plus clearing
of previously reported buffers that closed. It accepts the declared `cxlsp`
identifier and bounded `previousResultIds`; actual known matching results return
`kind=unchanged`, while changed buffers return full current diagnostics. Closing
a reported buffer returns an empty full result with `version=null`, so the
client can discard old findings. The service does not scan unopened files or
claim compiler coverage for them. Snapshot/configuration changes invalidate
ordinary result IDs; shutdown releases this session state.
