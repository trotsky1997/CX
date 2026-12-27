# S40 G1 actual Native typed TOML test decoder

Independent test-only consumer of the existing Native counted parser,
no second parser, no vendor or Hosted fallback. Reads actual stdin
bytes into bounded32MiB owner; embedded NUL preserved to actual parser.
Propagates actual typed tree only on full document parse. Walks stable
tree IDs, entry order, correct parent/child links and depth, encodes
decoded strings/keys as JSON preserving NUL/control escaping and UTF-8.
Builds complete bounded128MiB output before fwrite/fflush; no accepted
partial serialization. The Native executable is not a general public
formatting or decimal helper.

Pinned official TOML 1.0 corpus toml-lang/toml-test tag v2.2.0
commit ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c,
https://github.com/toml-lang/toml-test/tree/v2.2.0,
version-specific tests/files-toml-1.0.0 (not all cases from both versions).
Official README JSON encoding specifies tables/arrays and typed leaf
string values. This intermediate Native protocol uses that exact shape
except float-bits, because selected snprintf does not support %g and
the broader decimal output module is not selected. Integer actual
int64 value converted with checked unsigned magnitude (including min),
float16 lowercase hex characters from actual binary64 object bits,
bool decoded and string decoded. Time/date actual typed, validated
exact source span (normalized by official test harness only). No raw
lexeme emission for integer or float, no hidden numeric parser. Host
test-only comparator projects binary64 bits to official float tag
semantics independently; not a product dependency. Table whose real
keys are type/value remains a table with tagged children; a leaf has
both type and value JSON strings. Date/time projection does not add UTC
conversion or promise leap-second precision. No full conformance until
actual corpus execution.

Actual transport status0 success, 2 invalid syntax, 3 unsupported
scalar, 4 resource/actual bad_alloc, 5 transport/invariant failure.
Every normal error emits stderr JSON schema cx.native-toml-decode-error.v1
with status invalid/unsupported/resource/transport, numeric actual
ParseError code, byte/line/column, numeric ScalarStatus and LexError,
hasRelated and relatedByte/Line/Column. Source points default byte0
line1 column1 when no source location exists. No stdout on parse or
serialization failure. Actual failed output transport can leave partial
bytes but nonzero5; unsupported, resource, crashes/timeouts and
transport are never counted as successful invalid-case rejection.
No shell, hidden retries or external parser.

Direct prerequisite test: reuse same actual CP159 selected SDK and
seven exact current cursor/lexer/scalar/tree/Reader/value/document
objects of CP164 actual accepted document gate. Cross-profile scalar
noexcept actual retained proof54 weak comparisons, compare one new
test-only decoder's weak bodies/relocation roles with actual scalar.
One new Native compile + actual internal link of same eight objects.
Four distinct direct transport cases (not official replay):
actual success exact typed int64 bounds, binary64 rounding/signed zero/
subnormal/inf/nan, decoded control/high string, dates, arrays/tables
incl table keys type/value, two array table elements. Actual duplicate
syntax invalid status2 with prior relation; actual overflowing decimal
unsupported3; actual bounded depth resource4. Real stdin/stdout,
process status and diagnostics preserved. No whole grammar or Strict
claim, no corpus run in this prerequisite. CP169 first real decoder compile rc1/2704625838ns,
actual semantic diagnostic at decoder.cpp15:9 written token std of
std::fprintf, "undeclared name". Actual selected CP159 cstdio
explicitly excludes formatted declarations; no object/link/target/
corpus action ran. Preserve actual raw
work/cp169-native-toml-decoder-direct/receipts. Root-approved
CP170 source-only correction uses fixed512-byte diagnostic stack
buffer with checked literal/decimal append, checked real selected
fwrite and fflush(stderr), same schema/status/source fields and
no allocation in error serialization (including actual bad_alloc
handler). No formatted SDK facade or changed parser. Observer
removes only unsupported fprintf import requirement. Fresh one
changed decoder compile only, no prior provider replay. Actual
results CP170 actual6/6 PASS:
* Changed decoder actual compile rc0/1.471342548s, ELF67608B/63
  actual dependencies, zero diagnostics. Real parse_document strong
  provider relocation and genuine selected fread/fwrite/fflush,
  stdin/stdout/stderr roles. 14 new cross-profile weak exact
  comparisons, no differences or aliases (prior54 retained).
* Same eight exact actual objects internal link rc0/1.270082307s
  executable127328B device35/inode7100689; validatedInputs/Image,
  13 archive inputs,29 members decoded,14 selected, actual
  cstdlib2,stdio6,errno1.
* Actual typed target rc0/.064788925s, stdout952B, stderr0.
  Verified actual binary64 tags for signed zero, true subnormal,
  0.1 and nonfinite; typed integer extrema, counted decoded string
  NUL/high, date forms, arrays/table-shape and array-of-table.
* Actual invalid2/.016844203s, no stdout, stderr192B genuine
  duplicate code7 byte4,line2,column1 related byte0.
* Actual unsupported3/.008338440s, no stdout, stderr198B actual
  scalar status2 code10 byte7,line1,column8.
* Actual resource4/.016078652s, no stdout, stderr199B actual depth
  code11 byte259,line1,column260. No relabel or fake success.

Raw native-local work/cp170-native-toml-decoder-direct/receipts
33 files456964B, exact actual decoder identity and all six actions,
inputs and original process statuses, ELF and linkage evidence.
CP169 actual prior failed compile 2.704625838s retained separately.
Official corpus is a later distinct direct parser exercise on this
actual executable, not yet run here. No prior provider replay.
