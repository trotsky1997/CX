# S40 G1 counted Native TOML lexical scanner (draft)

Uses actual CP160 SourceCursor UTF-8/CRLF/BOM provider, not a second
decoder. TOML1.0 https://toml.io/en/v1.0.0 lexical string/key/comment
rules only, full grammar and official corpus not yet complete.
Key versus value mode distinguishes dot from decimal/raw scalar.
Counted punctuation, horizontal/newline, comment and raw scalar
tokens preserve original byte and codepoint spans. Key/name and
string own decoded bytes; caller token is reusable; no borrowed
text survives source lifetime except offsets. All four string modes,
opening newline trim, CRLF normalization, multiline basic continuation
and closing runs of 3-5 quotes, basic escapes and Unicode scalar
validation, literal backslash, raw control rules, leading BOM mapping.
Escaped NUL is lexically valid; manifest policy later refuses it.
Raw scalar lexing intentionally does not validate numeric/date values.
Only exact YYYY-MM-DD + one space + HH: begins a spaced date-time
scalar. Tabs/multiple spaces remain separate; lane5 complete counted
parse_scalar semantics apply later. Terminal lexical errors preserve
offending unit point and clear partial decoded value; repeated next
cannot falsely publish a token. Raw source extent is caller bound;
decoded output never grows larger than source span, but allocation
failure may propagate; whole-document resource constraints are future
parser gates, no arbitrary lexical success on unsupported semantics.

Actual direct seven-group fixture: original spans/punctuation/BOM,
single basic/literal and quoted keys, multiline quotes/continuation,
date boundary and intentionally invalid scalar spelling tokens,
16 distinct invalid string cases, comment/UTF8/control positions,
inline delimiters. No grammar/tree/consumer migration. Retain same
actual CP160 cursor object only after exact same immutable CP159
driver/sysroot and current dependency device/inode/bytes/timestamps
checked, no replay cursor fixture; compile actual lexer and fixture
once each, physical edges, internal link, target42 and exact allocation
map/release balance. Runtime measurements pending, no Strict claim.

## Actual CP161 results

Actual immutable CP159 selected ordinary Native 4/4 direct gate.
Real lexer provider ELF32064B2.637721197s, fixture
ELF68664B11.597953435s, both38 complete dependency inputs and
accepted typed facts/zero diagnostics. Retained genuine CP160
SourceCursor4128B object after same driver/sysroot and exact
current input identity checks, no source or fixture replay.
Actual one strong Lexer::next and three SourceCursor cross-TU
function edges. Internal cxclinker validated inputs/image and
produced69744B8.081733187s, 12 objects, 7 selected archive members,
2173 checked input relocations. Actual target42 .019627684s all
seven lexical groups, 25 exact maps/releases1432B, zero
outstanding maps/brk/stdout/stderr. No scalar replay, no full
grammar/tree, consumer migration, Strict or Native generation.
Actual raw work/cp161-native-toml-lexer-direct 29 files3187981B.
