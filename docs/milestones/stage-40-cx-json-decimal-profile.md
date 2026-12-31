# S40 next actual locale-independent JSON prerequisite

Actual CP23 original Native source stops at owned vendor
nlohmann/json.hpp:7030:2 <clocale>. RFC 8259 section 6
https://www.rfc-editor.org/rfc/rfc8259.html requires dot,
not ambient locale, in number lexemes. Existing CX canonical
JSON byte profile stays single; vendor lexer keeps its real
grammar/state machine, no locale-dependent rewrite. Full
validated lexeme is passed to CX owned decimal bridge.
Native uses actual selected ordinary binary32/64 float_parse
provider, exact consumed end. Maintenance uses genuinely
locale-independent std::from_chars; range failure after full
conversion classified by mathematical sign of normalized
decimal order (no floating heuristic, exact bounded exponent
comparison), signed zero for rounded underflow and signed
infinity for overflow, existing vendor finite rejection.
No hidden Native fallback. Real Grisu2 IEEE finite serializer
unchanged; remove locale-dependent long-double fallback,
explicitly reject unproved types. Existing null dump for
NaN/inf remains actual contract. Tests verify actual C and
C.utf8 (only installed locales), signed zero, midpoint,
minimum subnormal, max finite, overflow, strict comma and
malformed forms, exact bit roundtrip; no claim locale set
not installed or arbitrary binary rounding proof. Actual
Native provider precursor already passed its independent
bit-pattern gate; selected package and matching JSON profile
gates pending, no full Native JSON body/self-host claim.

Actual CP25 Native bridge direct first PASS3/3
1.752852316 s, raw json-decimal-native-source. Genuine
matching CP24 compiler and retained separately proved CP24
float provider object: compile .592729402 s, bridge ELF5368 B
and 8 actual input identities; native internal link
.937868423 s, 11 objects/480 relocations/32928-byte image,
selected errno1/output1, EH0. Real target42 .015095757 s
with exact marker cases=12, actual signed-zero/bit-boundary
and full-extent/no-mutation checks. No provider recompile or
external fallback. Actual canonical maintenance profile
targeted g++ compile/link 5.495587354 s, physical executable
709056 B, raw json-decimal-profile-maintenance. Real process
under LC_NUMERIC C target42 .018238716 s and C.utf8 target42
.015887436 s, each exact 12 cases/5 bit roundtrips. Real
vendor decimal parser/Grisu2 dump, malformed comma/trailing
grammar, signed zero/subnormal/midpoint/range/nonfinite-null,
exact exponent cancellation verified. Only these two actually
available locales, no fabricated alternative decimal locale.
No full maintenance CX PCH repeat, no full Native vendor
body/self-boot claim. Matching selected cstdlib provider
package verification still pending.

Matching installed-only bridge target adds exact public
<cstdlib> selected aliases std::strtof/std::strtod/std::atof
bit/end checks, physical dependency on all three installed
headers; one same target (12 prior bridge checks + 3 public
checks), no repeated direct retained provider or maintenance
locale tests. No long double or other cstdlib claims.

Matching CP25 actual installed Native bridge PASS3/3 first
1.665933202 s, raw json-decimal-native-installed, genuine
installed-g1-cp25-allocator-opaque-float-utc-runtime. Native
compile .605047706 s, ELF6000 B/10 actual input identities
(including all three selected cstdlib headers), actual
internal link .870694953 s, 11 objects/491 relocations/
37024-byte executable, cstdlib archive decoded4/selected1,
errno1/output1, EH0. Target42 .018173845 s actual markers
cases=12 and selected cstdlib public aliases=3. No source
overlay or retained-provider object argument; genuine
selected archive extraction. Actual binary32/64 aliases
strtof/strtod/atof bit/end checks, existing decimal bridge
boundaries; direct and maintenance gates not repeated.
Full Native vendor-level JSON body remains unproved.

Final CP25 actual original CX main using matching selected
Native SDK crossed <clocale>, now at owned vendor
nlohmann/json.hpp:14467:2 <cctype> (isdigit), actual
compile 2.363262167 s, outer2.527865074 s, no
object/link/target. Raw cx-entry-selected-g1-cp25-allocator-opaque-float-utc.
No full Native vendor or self-bootstrap claim.
