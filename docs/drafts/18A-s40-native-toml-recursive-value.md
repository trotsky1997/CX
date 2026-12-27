# S40 G1 Native TOML recursive value grammar

This separate internal grammar module consumes the real shared Reader,
Lexer, SourceCursor, ScalarResult and owning Tree. No second token/key
parser, no second table-state implementation, no vendor stream facade.
One value per call; starts at first value token, leaves the current
token on the last token (string/scalar or closing delimiter). Caller
owns statement boundaries and whole document publication. Temporary
node/entry references do not cross Tree growth, only stable IDs.
Move decoded strings to owning node storage; no borrowed tree text.
Array and inline table container extents include original opening and
closing delimiters. Scalar/span kind and exact validated numeric result
come from the actual typed scalar module. Retain date/time spelling by
source coordinate, not a new datetime conversion. Lexical and scalar
errors use actual Reader and source positions, including unsupported
float/range/leap/resource outcomes. No successful document on failure:
the caller discards its private staged tree, rather than treating an
incomplete internal arena as valid.

TOML 1.0 spec: https://toml.io/en/v1.0.0#array and
https://toml.io/en/v1.0.0#inline-table. Arrays permit mixed values,
comments, line endings and a terminating comma; missing/extra
separators fail. Inline tables allow horizontal trivia only between
entries, no trailing comma. Newlines are valid inside nested arrays
or multiline values, not between inline entries. Dotted/quoted keys
use the same decoded path insertion and prior related locations as
Tree; previously completed inline nodes cannot be reopened, while
dotted sibling assignments within an active inline node may merge.
Depth checked before recursion, node/structural depth resource caps
enforced by shared Tree, no speculative rescan or bypass.

Actual gate uses same immutable selected CP159 compiler/SDK,
retaining the four real accepted cursor4128B, lexer32064B, scalar18568B,
tree85208B provider objects and their dependency receipts. Scalar
provider alone was compiled -fno-exceptions and exposes the actual
noexcept parse_scalar declaration; new Reader/value/fixture and other
three owners use default language-EH, explicitly not same flags.
Only link if actual cross-profile repeated weak bodies and relocated
roles compare exactly, actual parse_value→parse_scalar same
header/mangled ABI/relocation, no generic weak waiver or exception
propagation across scalar boundary. Stop on first actual mismatch,
do not silently replay providers. Compile only Reader, value and new
fixture, internal link same seven objects, target42 all37 independent
controls. Include mixed typed values, signed zero, Unicode decoded
NUL string ownership after source change, precise CRLF span and
nested multiline values, duplicate canonically decoded keys, sealed
inline path and scalar/array conflicts, malformed syntax and explicit
depth/node/unsupported scalar failures. Actual allocation/release
trace required; no full parser/Strict/whole formatter claim. Document
parser/consumer migration separately owned.

CP163 actual5/5 PASS. Four retained dependency identities unchanged:
cursor4128B/14 dependencies, lexer32064B/38, scalar18568B/21,
tree85208B/53. Same immutable selected CP159 compiler37768272B and
SDK38517345B. Fresh actual Reader rc0/1.119274013s ELF37672B/56 files,
value rc0/1.074551893s ELF33224B/56 files, fixture rc0/1.068382461s
ELF87248B/55 files, zero diagnostics in all three. Actual38
cross-profile repeated weak comparisons exactly equal bodies and
relocation roles (zero different/aliases). Actual eight caller/strong
provider relocation edges, including value→scalar parse_scalar with
shared noexcept declaration, value→Reader scalar_failure/parse_key_path,
value→Tree put_key/append_array, Reader→Lexer next/SourceCursor consume,
fixture→value parse_value. No claim that all objects use same flags.

Same seven exact accepted objects, actual internal link rc0/
1.219911456s image114816B, validatedInputs/Image; 13 archive inputs,
29 decoded members, 9 selected (actual cstdlib2 and errno1). Actual
same-image target42/.064257846s, all37 independent typed and negative
grammar controls. Trace 168 paired maps/releases totaling63013B,
zero outstanding and no brk. No prior successful provider replay.
Raw native-local work/cp163-native-toml-value-direct/receipts
(34 files879103B) includes exact prior identity, weak comparison
and role-edge receipts, fresh compile facts/ELF, actual link and target.
No full document or full language/Strict claim; retained actual Reader
and value objects can be reused only under exact identity and actual
subsequent gate.
