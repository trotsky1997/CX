# Pattern command

`pattern` is a read-only JSON interface to the pattern consumer helpers. It writes one JSON value followed by a newline to standard output. The parent CLI owns argument parsing and registers the command; its `Options` fields are `pattern_operation` (default `explain`), `pattern_input`, and `pattern_directory`.

Provide JSON on standard input, or use `--from FILE` to select a JSON file. Relative input paths are resolved from the root, which is the current directory unless `--root DIR` supplies `pattern_directory`. File inputs must remain inside that root and are limited to 16 MiB. No manifest script is evaluated and no files are modified.

## Operations and input shapes

- `explain`: `{"specification": ..., "candidates": ["..."]}`. Calls `explain_patterns`.
- `tests`: `{"cases": ..., "rules": ...}`. Calls `select_test_patterns`.
- `diagnostics`: `{"records": ..., "rules": ...}`. Calls `select_diagnostic_patterns`.
- `when`: `{"values": ..., "conditions": ...}`. Returns `{"format":"cx-pattern-condition/1","matches":true|false}`.
- `workspace`: `{"specification": ...}`. Calls `workspace_pattern_members` using the selected root.
- `cxc-facts`: `{"observations": ...}`. Calls `cxc_editor_facts`.
- `source-map`: `{"sourceMap": ..., "location": ..., "reverse": false}`. `reverse` is optional and defaults to false; calls `cpp2_editor_location`.

Helper errors are reported through the project failure mechanism. This source has not been compiled or tested.