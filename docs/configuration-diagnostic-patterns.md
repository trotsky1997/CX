# Diagnostic selection in cx.toml

Diagnostic selection controls the displayed view of structured diagnostics.
It keeps the original diagnostic records and the compiler's operation status.

```toml
[selection.diagnostics]
field = "code"
include = [{ regex = '^CX[0-9]+$' }]
exclude = ["CX4002"]
max-results = 30
```

Plain strings compare literally. A value such as `"CX.*"` selects that exact
code; use `{ regex = 'CX.*' }` for a regular expression. Regex mode defaults to
`full`. Set `mode = "search"` for a substring search. The supported flags are
`ignore-case` and `multiline`, consistent with the Core regex API.

An empty include list admits all diagnostics. An exclusion always wins over
an inclusion. Input order is retained before the existing terminal renderer
puts errors first. `max-results` applies after matching; zero leaves the
selection unlimited. The terminal retains its usual brief summary format.

The selectable fields are `code`, `file`, `severity`, `message` and `provider`.
`file` reads the diagnostic's structured `source` or file location, normalizes
separators to `/` and uses project-relative paths when the location is inside
the declared project root. An outside location stays outside that scope.

```toml
[selection.diagnostics]
field = "file"
include = [{ regex = '^src/.*\.cpp$' }]
exclude = ["src/generated.cpp"]
```

Provider selection reads the explicit provider field. Existing CX diagnostic
formats that identify their emitter through the structured `provenance` tag
use that tag as the fallback. Neither file nor provider selection extracts
facts from the diagnostic message.

Terminal output explains how many records were hidden by configuration.
JSON keeps all original records and adds a `displaySelection` object with the
visibility decision and its reason. This is a display choice: an excluded
error remains an error, and selecting no records cannot turn a failed compiler
invocation into success. Restored diagnostic records use the current rules.

Invalid patterns report a structured field path, including the array index
and `regex`, `mode` or `flags` field that failed. TOML source locations come
from the syntax tree and retain quoted keys, dots, brackets and escaped quotes.
The nearest declared field is marked as such when a more precise location is
unavailable. Manifest fragments and an exact inherited workspace-policy field
can supply their own source locations.

TOML line and column refer to the declaration. They are not offsets inside
the regex. When the regex engine supplies no internal error offset,
`pattern_offset` is `"unknown"`. An unavailable source also keeps its source
precision unknown. Runtime matching failures retain the affected diagnostic
and attach a structured selection error instead of silently discarding it.

The unit source is `tests/diagnostic_patterns.cpp`, with fixed TOML inputs in
`tests/fixtures/diagnostic-patterns`. This implementation round authored those
tests without compiling or executing them.
