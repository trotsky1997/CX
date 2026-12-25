# Standalone public API reference renderer (development slice)

The viewer is a separate consumer of the public declaration index described in
[Public API index](public-api-index.md). It does not run CXC or Clang, infer
exports, or replace the existing documentation website build.

Given an index from the generator, create a new output directory:

```bash
node site/api-reference.mjs /path/to/public-index.json /path/to/new-reference-directory
```

The output contains:

- `index.html`: packages, their declared versions, and public module links.
- A module page for each declared public module, including explicit notice
  when the producer emitted no symbols for that module.
- A page for each qualified symbol, with separate overload records. Stable
  producer anchors identify overloads within each page. The generated page
  filenames are scoped to the input artifact; they are not promised stable
  across releases.
- `reference.json`: view data with package/version/target scope and links.
- `search.json`: module, symbol and individual overload entries including
  signature, source coordinate and anchor when reported.

The renderer accepts public-only compiler index provenance and refuses private
or inconsistent input. Comments and signatures are displayed as escaped text;
unknown signatures, types and source locations are explicit rather than
guessed. It links only HTTPS source URLs that match the declared sourceBase, encoded
repository-relative path and reported line. The declared sourceBase is
retained in the view and search artifacts. This checks coordinate consistency,
not revision authenticity; it never queries a source server. A clean output directory is required. None of the
generated pages execute scripts.

## Test

```bash
node site/api-reference.test.mjs
```

This executes the actual Python index tool using an explicitly synthetic
producer-contract fixture, then runs the actual Node renderer and examines its
HTML, output data, symbol links, overload anchor search records, unknown fields,
escaped comments, private rejection and invalid source URL rejection.

It does not establish that a real compiler-produced public declaration index
has been produced or integrated into the full website. That remains blocked on
the real Clang public API producer (or a future CXC producer with explicit
export/module evidence), and full site integration. Do not publish fixture
symbols as CX or CXC public API reference material.
