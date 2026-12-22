# Offline references for Core whole-stream readers

`cx doc reference` includes maintained, source-bound contracts for the Core
0.7 whole-stream reader family:

- `cx::io::read_bytes` and `cx::io::read_text`;
- `cx::io::ReadOptions` and its `max_bytes` member;
- `cx::io::ReadFailure`;
- `cx::io::ReadError` and its `reason`, `consumed`, `cause`, `progressKnown` and
  `utf8Offset` fields;
- `cx::io::default_read_max_bytes`.

```sh
cx doc reference cx::io::read_bytes --offline --json
cx doc reference cx::io::read_text --offline --json
cx doc reference cx::io::ReadError --offline --json
cx doc reference cx::io::ReadError::utf8Offset --offline --json
```

The catalogue records `availableSince: "0.7.0"` and the exact
[read.hpp](../../support/cx/core/read.hpp) snapshot SHA-256
`c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2`.
Earlier catalogue snapshots and their availability versions remain intact.
Summaries cover the inclusive default 16 MiB limit, at most one overflow-probe
byte, required nonempty caller-owned scratch, typed progress and endpoint
causes, discarded collected bytes on error, and strict UTF-8 validation with
an exact stream offset. Allocation failures follow the standard owning
containers; the error's consumed count is not a resumable token. The
[implementation contract](read-buffer-implementation.md) remains authoritative.

Signatures, symbol kinds, field positions and source jumps come from the
existing lexical declaration reader. The catalogue supplies summaries only
when the actual header bytes match; it does not synthesize declarations,
evaluate constraints or claim C++ semantic/AST resolution. A bundled raw header
can therefore report `version: "development"` alongside the maintained
`availableSince` value. A source-edited or unknown header does not inherit a
trusted catalogue summary merely because its filename matches.

The [four-query focused test](../../tests/doc_core_read.py) runs with an empty
PATH and unavailable compiler, scanner and curl paths. It validates JSON
Schema, written function templates and the real `ReadError::utf8Offset` field
line without invoking a compiler or accessing the network.
