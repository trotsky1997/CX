# Explicit MSVC response and resource inputs

Normal MSVC unit `options` and target `options` accept explicitly named local
`@flags.rsp` files. CX expands their ordered arguments before applying the same
free-option restrictions as literal options. Output, ABI and other owned
switches still require their existing structured fields. Top-level paths use
the action directory; nested `@file` paths use the containing response file.
UTF-8 (with optional BOM) and UTF-16LE BOM are supported by the reader. Depth,
file, byte and argument limits remain bounded; a cycle or malformed input is
an ordinary error. Imported response files become action inputs and are
recorded in `metadata.responseImport`.

`cx msvc response --from flags.rsp --root <project>` emits
`cx-msvc-response-import/1` with ordered `arguments` and explicit `files`.
Compdb also expands an imported action's local response file when no retained
CX writer arguments are present. CX's long-command response writer continues
to pass its generated `@file` to the compiler during actual execution.

Normal resource actions scan their real `.rc` source, quoted includes and
literal `ICON`, `BITMAP`, `CURSOR`, `RCDATA`, `MANIFEST` paths. Quoted includes
are followed with finite file and byte budgets. Found files join the action's
existing `inputs`; the report is attached as `metadata.resourceDependencies`.
Generated resource sources are marked `source-not-materialized` until present.
Explicit manual `inputs` remain available for preprocessor-dependent material.

The scanner is a literal dependency graph. It does not evaluate conditional
preprocessing or expand macros, so reports state `preprocessing=not-evaluated`
and `complete=false`. Missing paths, macros and angle includes retain their
source file and one-based line/column reason. The real resource compiler still
determines the actual program behavior.

For a direct local query, write a request such as:

```json
{"source":"src/app.rc","searchDirectories":["../include"]}
```

`cx msvc resource-dependencies --from resource-request.json --root <project>`
emits the same bounded closure and returns nonzero when unresolved diagnostics
are present. Relative search directories are resolved beside the initial
resource source and retain that meaning throughout the include closure.
No compiler is launched by either inspection command.
