# Core values in a Model

This offline C++29 Strict example consumes the independent native package
`cxcore-model@0.2.0` and imports `cx.core.model`. The bridge depends on
`cxcore@0.6.0` and `cx-model@0.2.0`; the base Core package has no Model or JSON
dependency. This example uses the bridge's public API without a separate
standard-library import.

From this directory, using a CXC SDK selected by `CX_CXC`:

```sh
cx add cxcore-model@0.2.0 --index-dir ../../cx-index --offline
cx lock --index-dir ../../cx-index --offline
cx build --locked --offline
cx run --locked --offline
```

The explicit descriptor validates owning `cx::Text` and `cx::Path` fields,
round-trips `dump`/`dump_json`, and generates the normal Model schema. Text
length constraints count Unicode scalar values. An embedded NUL in a Path
produces `cx.path.embedded_nul`, the field location and byte offset, without
echoing the input path. The bridge neither reads the filesystem nor establishes
path containment. Its module exports the leaf hooks used by Model's ADL lookup;
the application does not textually include Core or Model headers.
