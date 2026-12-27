# S40 CP26 actual JSON Pointer ASCII digit prerequisite

Original CP25 actual CX native main stops at the sole
vendor nlohmann/json.hpp:14467:2 <cctype> include. Sole
actual std::isdigit use in JSON Pointer unchecked
null-to-array/object inference (14826); RFC6901 section 4
https://www.rfc-editor.org/rfc/rfc6901.html specifies ASCII
array-index digits, RFC8259 section 6 same ASCII number grammar.
One canonical owned predicate checks unsigned byte 0x30..39.
Replace only that real use, keep actual existing pointer
evaluation, leading-zero rejection, dash append semantics,
object keys and escape decoding. No locale mutation/fallback
or generic cctype facade. Unicode digit glyphs remain
byte-wise object keys, not array indices.

Actual selected Native direct all256 byte classifier,
10 accepted/246 rejected, emitted real counts and physical
internal object/link provenance. Separate targeted actual
maintenance vendor profile test all256 classifier and 128
ASCII reference token materializations (including NUL,
slash/tilde escape, numeric/dash arrays, others object),
valid UTF8 Arabic/fullwidth digit object keys, existing
array error IDs and prior array unchanged, parse/dump
roundtrip. This is actual targeted pointer behavior, not
full JSON Pointer conformance or Native vendor body claim.
No previous decimal/profile gates repeated. Actual gates
pending.

Actual CP26 direct current selected Native classifier PASS3/3
first1.655691007 s, raw json-ascii-native. Compile .591688061 s,
2264-byte ELF, four actual input identities; internal link
.843188673 s, ten objects/337 relocations/28832-byte image,
actual selected output1, EH0. Real target42 .021242796 s,
stdout exact bytes:256 accepted:10 rejected:246. No host
provider/external subprocess, no fake vendor body proof.

Targeted actual maintenance vendor JSON Pointer profile
compiled/linked 4.597106100 s, physical executable682008 B,
target42 .017824215 s, raw json-pointer-ascii-profile-maintenance.
Real pointer null materialization across 128 ASCII byte tokens
(including NUL), ten ASCII digit values, dash, escape sequences,
two Unicode digit glyph object keys, existing checked array
error IDs 106/109/404/402 and unchanged prior array, 132 actual
parse/dump roundtrips. Exact stdout bytes=256 digits=10
nondigits=246 actual_ascii_pointers=128 unicode=2 roundtrip=132.
No previous profile/decimal tests or product PCH repeated,
no generic cctype or complete Native JSON claim.

Final CP26 actual original CX main matching selected SDK
crossed cctype, now vendor nlohmann/json.hpp:17570:2
<iomanip>, actual compile 2.534006302 s, outer2.705526467 s,
raw cx-entry-selected-g1-cp26-guard-lease-output-rss.
No object/link/target; full Native JSON and own-source
self-bootstrap remain blocked.
