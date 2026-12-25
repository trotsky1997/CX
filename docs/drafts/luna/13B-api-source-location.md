# 13B — Public API source-location and provenance boundary

This guide documents the source-location contract implemented by
[`tools/docs_public_index.py`](../../tools/docs_public_index.py). It is a
consumer projection boundary, not a compiler or source-control verifier.

## What is accepted as public API evidence

The input is the `api.json` declaration document consumed by
`public_index()`. It must explicitly identify schema `1`, analysis
`"clang-ast"`, `private: false`, a target, compiler version, declared package
modules, and each exported symbol's package, module, qualified name, USR,
anchor, kind, and `exported: true`. A lexical `cx doc reference` result or an
editor fact stream is not interchangeable with this producer document: the
generator rejects those shapes instead of promoting them to public exports.

The producer's identity fields remain distinct. Package, module, qualified
name, USR, and overload anchor are retained in the generated
`cx-public-symbol-index/1`; duplicate identities or anchors are rejected.
Non-exported rows are omitted. A declared module with no emitted symbols is
still represented as `no-symbols-emitted`, which does not claim that a
compiler proved the module empty.

## Source coordinates: reported versus unknown

For an exported row, `sourcePath` is reported only when it is a non-empty
repository-relative path and `line` is an integer from 1 through
`2**53 - 1`. The implementation rejects absolute paths, `..`/`.` path
components, backslashes, drive-colon syntax, and control characters. These
checks prevent a public index from presenting a path outside the producer's
declared repository scope.

If either coordinate is absent or out of range, the output is explicit
unknown data:

```json
{"path": null, "line": null, "url": null, "status": "unknown"}
```

The generator does not infer a line from a comment, source lookup, signature,
or diagnostic text. A missing signature is likewise retained as `null`.

## Optional source URL provenance

Without `--source-base`, a valid local coordinate has `status: "reported"`,
its repository-relative `path`, and its numeric `line`, but `url: null`. With
`--source-base`, the base must be an HTTPS revision-qualified directory URL;
the implementation rejects whitespace, credentials, query/fragment text, and
backslashes. The resulting URL is the supplied base plus the encoded path and
`#L<line>`. The tool does not discover, fetch, or authenticate that revision.
Therefore a URL is a reproducible pointer supplied by the caller, not proof
that the remote file or line currently exists.

## Small contract fixture

[`tests/luna_13b_api_source_location.py`](../../tests/luna_13b_api_source_location.py)
imports the production generator and checks one positive reported coordinate,
one missing-coordinate unknown result, and negative controls for a lexical
report, private evidence, and unsafe traversal. It is a stdlib-only contract
test and is intentionally not a native `cx doc` producer test. The native
producer/Clang API worker remains pending; no generated `api.json` from that
environment is claimed here.

When the source and producer are available, the narrowly scoped command is:

```bash
python3 tests/luna_13b_api_source_location.py
```

