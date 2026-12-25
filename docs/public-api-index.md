# Public API reference index (development slice)

The versioned reference is separate from the hand-written manual and task
guides. The initial index generator consumes the declaration records emitted by
`cx doc`; it is not a C++ parser and does not convert lexical source matches into
public export claims.

## Generate the input

Use a configured CX environment with the Clang API worker and compatible
toolchain. From a module project whose `[package]` declares its public
`exports`, run:

```bash
cx doc --offline --out generated-docs
```

This produces `api.json`, a Markdown reference, and a local HTML reference.
Do not use `--private` for an input meant for a public reference.

From the CX repository, using Python 3:

```bash
python3 tools/docs_public_index.py /path/to/generated-docs/api.json --out /path/to/public-index.json
```

For repository source links, additionally supply `--source-base` with an HTTPS
browse URL rooted at the exact source revision used by the producer. The tool
does not discover or verify that revision. Omit the option for local provenance
paths without remote source links. Use a new output path for each generation;
existing index files cannot be replaced by this command.

## Output

The `cx-public-symbol-index/1` document groups declarations by package ID,
declared package version, public module, and qualified symbol. Overload entries
retain the producer's USR, anchor, kind, signature, type, comment, and reported
source coordinates. Missing signatures or source coordinates are represented
as null instead of invented. Module entries with no symbols emitted remain
visible without asserting that the public surface is empty. Target, analysis
kind and compiler version travel with the index.

The input must explicitly represent a public-only compiler-produced CX document
(`schema: 1`, `analysis: clang-ast`, `private: false`). Each included row needs
explicit export evidence and a declared public module. The projection rejects
missing or conflicting identities; non-exported rows are omitted. It does not
copy arbitrary input fields, private layout data, or example bodies. This
validates the input's declared contract, not the truth of a hand-edited JSON
file. Publish only trusted producer output.

## Tests and current boundary

```bash
python3 tests/docs_public_index.py --cx /path/to/cx -v
python3 tests/docs_public_index.py --cx /path/to/cx --producer Producer.test_actual_cx_doc -v
```

The first command includes contract fixtures labeled synthetic, actual CLI
artifact creation, rejection of incomplete/private evidence, and a genuine
local `cx doc reference` lexical report that must not be mistaken for the API
producer. The second command requires a working Clang producer and checks that
an exported module's two overloads remain separate while its private function
is omitted.

On the Linux milestone recovery host, the first suite passed seven cases. The
optional real producer test failed before extraction because `clang++` was
unavailable. The CXC editor facts currently inspected do not carry sufficient
module/export metadata for a substitute public index. End-to-end publication
and website-wide symbol routing remain incomplete; the generator contract
results do not certify compiler-produced public reference completeness.
