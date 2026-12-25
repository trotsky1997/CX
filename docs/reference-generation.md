# CLI and cx.toml reference generation

Generate documentation from the actual built CX executable, independent of the site renderer:

```sh
python3 tools/reference_catalog.py --cx /path/to/cx --out /path/to/reference
python3 tests/reference_catalog.py --cx /path/to/cx
```

The tool invokes `cx help --format=json-v2` and `cx project schema --json`. The output includes faithful JSON documents (`cli.json`, `manifest.json`) and sectioned Markdown views (`cli.md`, `manifest.md`).

Canonical paths, compatibility aliases, old handlers, output protocol classification, option arity, types, validation, conflicts and dependencies come from the executable. Missing default or deprecation metadata is explicitly marked as not declared; no unsupported commands are invented.

Schema branches retain exact JSON Pointers, including oneOf indices, const/enum discrimination and references. Shared/recursive refs are not expanded or collapsed; JSON retains all producer fields. The generator fails on incompatible producer formats and does not create output for rejected input.

The site can consume these files as generated reference data/page sources; no renderer integration is implied.
