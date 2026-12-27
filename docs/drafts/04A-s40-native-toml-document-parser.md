# S40 G1 actual document grammar over shared Native TOML values (draft)

CP160 actual source cursor4/4 + scalar5/5, CP161 actual lexer4/4,
CP162 actual tree/path4/4 with stable ordered entries, bounded collision
and depth guards. Lane5 owns independent value grammar; the same
Reader/key-path and Tree insertion apply in inline and document
contexts, no duplicate parser. Reader owns token mode switch, exact
first lexical/scalar/Tree diagnostic and failure-only byte-to-
codepoint mapping through accepted SourceCursor. Raw scalar is a
counted source range, no implicit numeric conversion or fake value.

Actual document parse takes counted source, applies byte limit before
work, builds local owning tree with stable IDs, checks full document
consumption and publishes output only on acceptance. Failure clears
destination and never yields a partially usable syntax tree. Explicit
header and double-bracket AoT delimiters must be adjacent, dotted key
resolution shared, whole key-value statement ends with newline/EOF
after optional whitespace/comment. Top-level root retained before
tables. Table headers preserve only actual declaration spans, never
fake contiguous body. Values left at final syntax token, callers
advance next lexical mode; all array/inline rules from lane5 actual
value owner. Parser limits32MiB/262144/256/probe128; actual manifest
96/finite/no NUL/no date policy remains separate after syntax.

Real six-group integrated document fixture includes empty/BOM/comments,
mixed typed values/dates/array/inline, implicit header promotion and
dotted/normal table, nested latest AoT, exact UTF8/BOM/CRLF key/value/
header/line-column spans, malformed/duplicate/first-related and
unpublished failures, explicit node/byte/depth and unsupported scalar
diagnostic. Ordinary Native gate needs actual retained matching
cursor/lexer/scalar/tree and Reader/value provider objects, exact
dependency identities, one actual document provider + fixture compile,
real cross-TU physical/runtime/internal link and target42. No replay of
previous bounded controls; no actual result yet. Full TOML1.0
conformance remains independent required official version-specific
decoder corpus; actual typed projected tagged numeric values (not raw
number source) and valid/invalid counts reported. No consumer migration
or original formatter acceptance before actual parser conformance.

## Actual CP164 document evidence

Immutable CP159 selected ordinary Native full4/4 direct gate:
genuine document provider ELF61328B1.983624326s/56 deps and fixture
ELF90872B1.470826997s/54 deps, complete actual accepted typed facts
and zero diagnostics. Six retained current cursor/lexer/scalar/tree/
Reader/value object identities and input tuples matched, no replay.
Actual eight physical role edges, 38 earlier actual exact weak
comparisons retained plus16 new cross-profile comparisons exact
(no differences/literal aliases). Internal cxclinker accepted and
validated inputs/image 127104B 1.218758770s,
19 objects, 9 selected archive members,
4329 checked relocs. Actual target42 .115586446s all6 integrated
document groups, 292 exact map/release pairs90905B zero outstanding,
brk/stdout/stderr. Empty/BOM/comment, values/tables/AoT, original
spans, malformed/duplicate/related, output clearing and resource/
unsupported diagnostics all executed. This is bounded real document
grammar evidence, not full TOML1.0 official corpus or consumer
migration; no Strict or Native generation claim.

Actual raw work/cp164-native-toml-document-direct 31 files4384191B.
