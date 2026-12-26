# S39 - Built-in Native Cpp2 source mapping and diagnostic evidence

## Actual in-memory source origin

The built-in scalar Cpp2 frontend projects its supported syntax
into the existing Native analyzer/lowering pipeline; the caller
retains the actual original .cpp2 bytes and an explicit in-memory
mapping for the generated stream. No third-party cppfront process,
generated on-disk C++ source, textual #line-only reconstruction,
external compiler, or user-supplied source-map sidecar. The source
grammar and exact admitted scalar scope are defined by the actual
frontend owner, not this source-position helper.

NativeCpp2SourceMap owns the original immutable image and scans its
physical line starts once. CRLF is one physical break, lone CR/LF
are supported by the position index; columns are one-based byte
columns, not tab-expanded display or Unicode scalar columns.
Translated emission appends actual copied source spans only after
byte equality/extent validation. Synthetic punctuation can anchor
to its actual governing source token but is not a written byte range;
unmapped synthetic whitespace has no location, never a guessed
source column. EOF may anchor to the real original EOF as a point
only. Adjacent byte-identical contiguous source spans or identical
anchors merge; maps are bounded to the configured original/generated
byte and segment limits and invalid extents fail closed. Ordered
segments and physical line starts are searched without reparsing;
the last queried point is reused for actual repeated line/column/
presence requests. Work counters are actual query/lookup/reuse
and byte/segment accounting. No manual source checksum.

The Preprocessor and SyntaxUnit receive the actual generated
primary stream and source map. The driver records the actual
opened original image identity in its existing dependency facts;
the generated stream is not an additional original written file.
Mapped positions ignore generated presumed line renaming. Actual
source token end and identifier range are provided only where the
whole retained direct token is a copied original contiguous span.
Synthetic anchors may produce a genuine point, not a fabricated
written range. Diagnostic description, SourcePositions consumers,
typed observations and LowerIR use original file and physical
positions, with no reported source position for unmapped bytes.
Existing unmapped ordinary C++ inputs retain their original route.

## Actual gates

The direct map unit linked against the real production map object
checks copied contiguous merge, reordered source offsets, explicit
anchor and unmapped spans, real CRLF/lone CR and BOM position behavior,
EOF point authority, memo reuse and bounded invalid-origin and
mismatching copy rejection. It is a compiler implementation unit,
not a Native user program or invented compiler receipt.

The independent actual CXC fixture compiles and internally links a
real .cpp2 CRLF source in Strict mode; its typed declaration and
direct call observations must retain original physical line/byte
columns, dependency facts must identify the actual original input
extent, and the physical executable returns 42. A modified source
with tab-indented undefined identifier must produce a real semantic
error at the original source byte position with the exact copied
written-token range; no stale successful object/typed facts are
executed or replaced. Separate controlled Strict signed overflow,
unsupported source directive and incomplete syntax must refuse
fresh output with original mapped diagnostics, not a generated
.cpp source or forged presumed file. Restoring the actual original
source must reproduce a valid compiled/linked/running artifact.
Prior accepted artifacts on failure are preserved rather than
mistaken for a successful new compilation.

Upstream experimental syntax references:
[Cpp2 declarations](https://hsutter.github.io/cppfront/cpp2/declarations/),
[functions](https://hsutter.github.io/cppfront/cpp2/functions/),
and [cppfront integration](https://hsutter.github.io/cppfront/welcome/integration/)
describe the experimental spelling and conventional line mapping.
The current built-in CXC scalar subset is independent and does not
claim full cppfront language or debug/source compatibility.

## Evidence

Pending actual shared CXC candidate. Actual tooling/work and
physical diagnostic receipts recorded after the real gates,
not estimated from the source.
