These small TOML files are source-location inputs for
`tests/diagnostic_patterns.cpp`. They are not build or comparison records.

`cx.diagnostics.toml` contains a deliberately invalid regex in the second
include entry. Its TOML string starts on line 3, column 32. `quoted.toml`
contains literal dots, brackets and an escaped quote in keys, plus nested
array indexes. Its first regex value starts on line 3, column 13.

The workspace pair supplies a distinct inherited policy declaration, so a
member's resolved rule can report the actual workspace TOML location.

The unit executable takes this directory as its only argument and links the
normal CX implementation objects without CLI main.cpp. It uses no compiler,
network collector, payload, digest or external tool invocation. The Project
case writes a tiny temporary manifest pair to exercise real configuration
resolution.

The test source and fixtures have been authored only; they have not been
compiled or executed in this round.
