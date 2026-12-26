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

Actual final-candidate source-map CLI passed 10/10 in 0.342741391 s,
using the actual built-in Native CXC frontend. The CRLF primary
original mapped.cpp2 is 148 bytes; in-memory generated text118
bytes, tokens33, functions2, parameters1, statements3. Exact mapped
tokens25/synthetic4, copied bytes74/anchored13/unmapped31, segments58.
Actual map point queries46/reuses30/range queries0/lookup steps135
for accepted object, identical again after restoring original source.
Zero range queries in the accepted path is not a claimed range proof;
the actual semantic negative below independently observes the exact
written-token range. Actual typed walk30 nodes, 3 declarations, 5
expressions, 4 conversions, one direct call, 2 lowered functions/
2 blocks/7 instructions. Original identity declaration at 3:1 and
call at 6:19 preserved. Dependency facts complete/cacheable, primary
input exactly one actual identity and 148 bytes (no generated source
file or include probe). Actual strict validated object2720 bytes.

Initial compile8.337969 ms, internal link3.865273 ms, execution
exit42 in 0.598616 ms. Actual validated link2 objects/11 relocations/
4096-byte executable, SDK archive decoded2 selected0, runtime
requests1/built1. Modified same-source tab-indented undefined
identifier rejected rc1 in 7.255549 ms; actual original mapped.cpp2
semantic diagnostic 7:9 undeclared name, system=false, code null,
actual written-token range inclusive 7:9 through 7:21, byte columns
not tab-expanded. Prior successful object/typed/Cpp2/dependency facts
and executable remained unchanged; no failed or stale target executed.

Fresh actual negatives rc1/no object or accepted typed/Cpp2 output:
overflow.cpp2:3:12 CX3009 signed integer arithmetic overflows
(6.358066 ms), directive.cpp2:1:1 unsupported Cpp2 source token
(8.051841 ms), incomplete.cpp2:3:1 unterminated Cpp2 block
(4.908066 ms). No generated .cpp or map sidecar appeared.
Restored same-source compile7.996671 ms, internal link6.689476 ms,
execution exit42 in 0.758014 ms; same actual map/typed source
provenance and validated object2720 bytes/link2 objects/11
relocations/4096-byte executable. All actual raw stage receipts
retained. The direct production-map implementation unit also passed
on the final shared compiler build, independently of these actual
Native user executions. No duplicate build or extra rerun.
