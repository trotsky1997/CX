# Core Path and memory-copy example

This source-checkout example consumes the local `cxcore@0.4.0` package through `import cx.core`. It constructs and joins UTF-8 paths without filesystem I/O, then copies seven Buffer-backed bytes through SpanReader / transfer / SpanWriter using a three-byte scratch buffer, and verifies the copied payload.

From this directory, with CX and its matching CXC selected:

```sh
cx add cxcore@0.4.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

The checked-in manifest requests the six-flag C++29 profile and Strict. The first command adds the dependency; the lock pins its exact source. This is local source-package consumption, not a claim that an existing public SDK already contains version0.4. No files are opened/copied by the Path example; only memory bytes are transferred. Source and destination own separate buffers from scratch, and all owners outlive the borrowed endpoints.
