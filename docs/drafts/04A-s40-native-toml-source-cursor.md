# S40 G1 counted native TOML source cursor (draft)

First independent real lexical source prerequisite, not a parser.
TOML1.0 official https://toml.io/en/v1.0.0 and matching existing
toml++3.4 language version. Counted source cursor owns no bytes,
used synchronously while caller-owned extent remains live/unmutated.
SourcePoint uses byte offset and 1-based scalar line/column; spans
are half-open. Exact leading EF BB BF recognized only at initial
position, consumes3 bytes without changing initial line/column
(existing edit BOM behavior). Interior U+FEFF is a scalar; grammar
will decide validity. LF and CRLF normalize one newline scalar
but preserve raw byte width; bare CR invalid. ASCII NUL/control
recognized as scalar, not accepted TOML syntax; lexer owns context.
UTF-8 validates all scalar range, rejects overlong, surrogate,
truncation, unexpected continuation and beyond U+10FFFF. Invalid
unit or EOF is deterministic empty span at unit start; no state
advance or partial publish. Bounds checked by remaining bytes,
coordinate increment guarded. No heap allocation or locale.
Unit fixture actual six groups (all256 single bytes, mapping,
BOM/empty, boundary scalar values, invalid sequences, failure after
newlines) expects target42; actual compile/link/target/resource
instrumentation pending, no full parser or consumer migration.
No changes to vendor or original formatter until future real
whole syntax/tree acceptance. Native-first private shared source
contract; no second module implementation or compatibility API.

## Actual CP160 evidence

Immutable new selected CP159 base10 genuine ordinary Native direct
4/4 actions passed. Separate provider ELF4128B .434413734s and fixture
ELF17944B .436612041s, each14 complete input dependencies, accepted typed
facts and zero diagnostics. Exact3 demanded strong provider functions
(constructor C1, peek, consume), provider has no imports. Internal
cxclinker image16384B .838141298s: accepted validated inputs/image,
3 objects incl runtime core, 214 checked relocations, 0 selected
SDK archive members. Actual target rc42 .003991446s, all six groups
including actual every256 single bytes, mapping, BOM/empty, Unicode
bounds, malformed sequences and failure after newline; zero mmap,
munmap, brk and stdout/stderr. This is only the actual counted
source cursor, not grammar/tree, Strict or consumer migration.
Actual raw work/cp160-native-toml-source-cursor-direct 29 files1005566B.
