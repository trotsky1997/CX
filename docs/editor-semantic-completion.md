# Provider symbols, call snippets and import edits

Ordinary CXLSP `textDocument/completion` now consumes the existing provider's `workspaceCompletions`, current document `symbols[].completion`, and identity-bearing document completion entries. The normal completion and local source fallback paths remain available. No compiler or package lookup is started by a completion request.

Semantic candidates require an explicitly identified symbol (`identity: {provider, id}`, or the existing `symbolId` under the active provider), a provider snapshot matching the session, and a current target document with matching `version` and exact `sourceText`. An optional entry `textDocument` restricts URI/version, `applicableRange` restricts the cursor range, and `context` can restrict selected target/profile. Editing the buffer or changing its version/snapshot makes old candidates unavailable.

The input uses the existing `cx-editor-facts/1` provider container. This example is a workspace entry within that container:

```json
{
  "identity": {"provider": "my-typed-provider", "id": "math.summation.two-args"},
  "name": "summation",
  "kind": 12,
  "textDocument": {"uri": "file:///workspace/app.cpp", "version": 7},
  "completion": {
    "label": "summation",
    "detail": "int summation(int count, int value)",
    "insertText": "summation",
    "call": {"parameters": [{"name": "count"}, {"name": "value"}]},
    "origin": {"kind": "header", "name": "cx/math.hpp", "style": "angle"}
  }
}
```

Place this entry in the report's bounded `workspaceCompletions` array and bind the target document under `documents` as usual. For interactive use, `cx/updateFacts` imports the current provider report and returns the next snapshot. No additional CLI flags or completion protocol methods are required.

Outer symbol `kind` uses the existing LSP SymbolKind numbering when a nested `completion` object is present; nested `completion.kind`, when provided, is a CompletionItemKind. Direct completion items use the ordinary CompletionItem fields. `name`/`filterText` supply prefix matching; `insertText` explicitly supplies qualification. The service does not invent namespace qualifiers or infer visibility from a matching spelling. Same-label candidates with different provider identities or call forms remain separate.

The response carries the symbol identity, target URI/version and snapshot in `data`. Its primary `textEdit` replaces the actual current identifier, including an identifier suffix after the cursor. All ranges are computed from the current owning UTF-8 text and converted to zero-based UTF-16 positions.

## Calls and client capabilities

When the client advertises `textDocument.completion.completionItem.snippetSupport`, an explicit parameter list generates a call such as:

```text
summation(${1:count}, ${2:value})$0
```

Parameter strings are explicit placeholder labels. Parameter objects accept `name` or `placeholder`; snippet metacharacters are escaped as literal text. Explicit `optional: true` parameters are omitted unless `call.includeOptional` is true. The service neither evaluates default arguments nor fabricates argument values. The list is bounded to 64 parameters.

For a current document symbol, one supplied `signature.signatures[].parameters` array can provide the known arity. Multiple signatures require an explicit active signature before deriving call slots. Signature label strings are never parsed as C++ declarations: absent explicit parameter names become editable `arg1`, `arg2` slots. Workspace overloads can instead provide distinct identities and explicit `call` objects.

Clients without snippet support receive the insertion name for nonempty calls; an explicitly known zero-argument call can insert `name()`. Existing following parentheses are retained. Provider-supplied snippets can supply `plainText` for non-snippet clients, with the explicit symbol name as the ordinary fallback. No snippet placeholders are leaked to a plain-text client.

## Explicit header and module origins

Supported origins are:

```json
{"kind": "header", "name": "cx/math.hpp", "style": "angle"}
```

```json
{"kind": "header", "name": "local/math.hpp", "style": "quote"}
```

```json
{"kind": "module", "name": "cx.math"}
```

The equivalent short fields `header: "<cx/math.hpp>"` and `module: "cx.math"` are accepted. An explicit `required: false` means the provider already declares the symbol visible; it suppresses a new import edit. The service does not open the header/module, discover an installed provider, fetch a package, or resolve a filesystem origin during completion.

For an ordinary translation unit, the service reuses matching unconditional preamble directives and places new directives at a conservative existing directive/top-of-file anchor. Quote and angle header forms remain distinct. A named module's new imports go after its real module declaration and existing named imports. Header includes in a named module require an existing global module fragment and remain inside that fragment.

The insertion path preserves the buffer's LF/CRLF convention and BOM. It does not move declaration comments. Additional edits are zero-width, version-bound UTF-16 edits before the main replacement. If insertion coincides with the main edit, the directive and completion are composed into one main edit so the edits do not overlap.

Conditional preprocessor preambles, header guards, ambiguous/unrecognized import forms, an unterminated leading comment, or a needed header insertion without a global module fragment make that imported candidate unavailable. This is a supported preamble subset, not a C++ preprocessor or a module resolver. Ordinary local completions can still be returned. Source-model string/comment ranges keep semantic call candidates out of those literal contexts.

The dedicated unit sources exercise ordinary CXLSP requests, identities/overloads, exact source binding, snippets and plain clients, UTF-16 ranges after supplementary characters, additional and composed edits, CRLF, header/module origins, existing parentheses, and unsupported conditional/module preambles. The sources are registered in CMake and the native CX source list; no compilation or test execution was performed for this delivery.
