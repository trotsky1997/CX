# S40 G1 source-owned counted TOML scalar semantics

Actual CP159 original CX TOML formatter crosses cfloat and reaches
toml++ implementation unconditional ostream at10238; disabling its
formatters retains parser stream/locale/numeric dependencies. This is
the scalar half of a shared Native parser, not an ostream or charconv
facade. Grammar/tree, source spans, consumers and separate parser
integration are owned by the parser lane. No full TOML claim.

TOML 1.0 integer, float and date/time specification:
https://toml.io/en/v1.0.0#integer
https://toml.io/en/v1.0.0#float
https://toml.io/en/v1.0.0#offset-date-time
The scalar API accepts only one complete counted token; no scanning
past its extent, whitespace trimming, embedded NUL or partial success.
Signed decimal and unsigned nondecimal lexical bases have checked
signed64 magnitude, including the exact negative minimum; invalid
range is an error, no saturation or wrap. Underscores must separate
digits, no leading decimal zeroes except zero itself. Boolean case
sensitive. Date/time is calendar-validated for real Gregorian year,
month/day, hour/minute/second, fraction digits and optional offset;
accept exact T/t or single space and Z/z, local date/time distinct,
timezone-free local time cannot acquire an invented instant. Exact
fraction spelling stays in the owning parser's counted source span,
so no fractional truncation, precision loss or projection is implied.
The existing vendor only supported second0..59. Valid-shaped second60
is explicitly unsupported (no actual leap-second data/validation),
not successful admission. No UTC/date/time value conversion.

Binary64 syntax is checked before invoking the existing selected
freestanding-cstdlib float_parse.obj strtod (actual fixed integer
ratio and round-to-nearest-even implementation), not a generic C
parser masquerading as TOML grammar. Up to1024 input bytes normalized
to a fixed1028-byte stack buffer, with four terminating zero bytes
for actual provider lookahead. Reject incomplete conversion; preserve
errno across invocation; inspect actual binary64 bits for finite,
signed zero and subnormal distinction, not a floating comparison.
The actual vendor decimal from_chars branch rejects result_out_of_range.
Nonzero-to-zero underflow and finite-to-infinity overflow are
unsupported representability, not valid rounded/dropped values;
true nonzero subnormal accepts even if C sets ERANGE. Valid lowercase
inf/nan, optional signed spelling; NaN representation only required
to be NaN, not an invented payload. Distinguish invalid syntax from
unsupported valid-shaped range/leap/1024-byte resource bound. No
general float conversion, rounding-mode/fenv or decimal extension.
Application manifest consumer retains its actual finite-only and
quoted-date/time policy; formatter accepts syntactically valid typed
date/time and specials. No hidden floating operations, allocation,
locale or external vendor substitution in this module.

Actual gate: compile same scalar unit and independent
113-case consumer on matching CP159 selected SDK, physical ELF
exports plus actual strtod/errno relocations, exact dependencies and
zero diagnostics, internal link of those same objects, verify genuine
selected cstdlib/errno members, target42 with exact typed values and
negative controls. Observe real system allocation events separately
from source import scope. Additional actual Strict refusal only
compile/no object, no claim of general Strict admission. No replay
of earlier float macro gate. Full parser/formatter is separate.
CP160 actual selected CP159 compiler37768272B (separate immutable
SDK38517345B), full selected runtime, direct5/5 PASS:

* Scalar rc0/.515993448s, ELF18568B, 21 exact physical dependencies,
  zero diagnostics, actual strong parse_scalar and three actual named
  imports (strtod, cx_errno_location, selected string_view range
  exception helper). Real strtod/errno relocation evidence; no direct
  allocator imports. That exception helper is an existing bounds
  implementation dependency, not a claim of general exception safety.
* Consumer rc0/.467122047s, ELF25288B, 17 actual dependencies,
  zero diagnostics, strong main and actual scalar+errno imports.
* Actual internal link same two objects rc0/1.022568142s, image57472B,
  accepted validatedInputs/Image; 13 selected SDK archive inputs,
  29 decoded member records, 9 selected. Actual cstdlib2 and errno1
  members selected. Not a full SDK/runtime proof.
* Same linked image actual target42/.009145569s. All113 exact controls
  in fixture passed, no stdout/stderr, no target mmap/munmap/brk
  observed. Not extrapolated to the full parser.
* Actual Strict rc1/.567763346s, 64 actual CXN0001 diagnostics,
  first selected char_traits_core.hpp13:1 class outside checked fixed
  scalar-field object scope; safety report retained, no emitted object.

Raw native-local work/cp160-native-toml-scalar-direct/receipts
(28 files,364155B), exact argv/rc/times, physical source dependency
receipts and ELF symbol/relocation inventories, actual link facts,
target trace and Strict receipt. No prior replay or whole-parser
claim; consumer integration remains separate.
