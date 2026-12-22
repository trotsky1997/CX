# Bounded whole-stream reading

This ordinary CX user project imports `cx.core` from immutable `cxcore@0.7.0`.
It reads split UTF-8 and embedded NUL through a two-byte scratch buffer, checks
an inclusive byte limit and its one-byte overflow probe, and reads an empty stream
with a zero-byte limit.

```sh
cx add cxcore@0.7.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline --json
cx run --locked --offline --json
```

Select a complete CXC SDK through the normal CX toolchain configuration or
`CX_CXC`. The manifest requests Strict and all six C++29 profile flags.
The input is a memory stream; the helper also accepts conforming synchronous
readers. It never closes the reader, and errors carry consumed-byte accounting
rather than a resumable token. See [the API contract](../../docs/core/read-buffer-implementation.md).
