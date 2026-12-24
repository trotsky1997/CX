# CXC editor facts adapter

`cx::cxc_editor_facts(observations)` converts explicitly recorded observations into the `cx-editor-facts/1` envelope and passes that envelope through `editor::normalize_facts`.

The accepted input envelope has `provider`, `language`, and an optional `documents` object keyed by URI. Each document can carry `version`, `text`, `encoding`, `original`, and `sourceMap`, plus arrays named `symbols`, `diagnostics`, and `types`. A record may include `range`, `encoding`, `kind`, a stable supplied `identity` or `id`, `name`, `provider`, `original`, `sourceMap`, and kind-specific fields. Alternatively, `records` can hold flat records with explicit `uri` and `category` (`symbols`, `diagnostics`, or `types`). A type record must supply a type `kind`.

Ranges are admitted only when both endpoints and an explicit `utf16` or `byte` position encoding are present. If the same document text is supplied, the adapter uses `editor::position_offset` and `editor::offset_position` to validate and canonicalize endpoints. Invalid, reversed, or unsupported ranges are counted under `unsupported` with a reason. The adapter does not manufacture identities, source locations, compiler facts, or hashes. It does not parse C++ or invoke a compiler.

Type-specific C++ data is placed under `types[].cx`; generic type fields are copied there when no explicit `cx` payload is supplied. Python fields are forwarded only for a record whose provider is `python` and which sets `providerPayload` to true. Provenance fields supplied by the observation are retained on each fact and applicable document.

The adapter depends on the project’s `cx.hpp`, `editor_protocol.hpp`, `pattern_consumers.hpp`, and the existing `editor::normalize_facts`, `editor::position_offset`, and `editor::offset_position` implementations. It was not compiled or tested as requested.