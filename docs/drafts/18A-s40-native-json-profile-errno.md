# S40 G1 CP62: explicit CX JSON profile errno dependency

Actual matching CP61 original CX main crossed the selected begin/end
string adapter and failed at third_party/include/nlohmann/json.hpp:8250:9
on the real number lexer `errno = 0;`. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp61-range, actual rc1
4.333399932s, one complete diagnostic, zero omitted, no object/link/
target. The lexer uses real std::strtoull/strtoll and ERANGE; its local
include block7038–7050 does not include cerrno. The vendor separately
includes cerrno in its later JSON Pointer section14479, after this
actual use. No vendor edit or fake macro substitution.

One explicit owned dependency in support/cx/json_profile.hpp:
include <cerrno> before actual vendor header. Same CX-owned byte
profile, JSON_NO_IO and JSON_HAS_STD_ANY behavior unchanged. Existing
Native freestanding-errno wrapper genuinely defines errno as the
writable calling-thread slot via cx_errno_location(), and ERANGE via
actual cx errno values. Existing errno.cpp and strto.cpp provide real
slot identity and conversion; no new source, SDK, ABI, fallback,
algorithm or runtime verification claim. Hosted maintenance uses its
existing actual standard header. No prior errno/conversion test replay.

The corresponding actual changed-source proof is a single fresh
original CX entry compile using the same matching CP61 installed
Native compiler/SDK, exact original canonical manifest entry flags,
and new raw diagnostic/process trace receipt. It must either cross
the prior errno location to the next genuine diagnostic, or report
the real unchanged blocker; no accepted object/link/target unless
actually observed. No broad semantic or Strict admission inferred
from a dependency crossing, no self-bootstrap generation claim.
Source/doc remain isolated until CP61 immutable and explicit root
scope; no actual compile before exclusive lane6/root gate.

### CP62 actual matching original entry measurement

Actual changed CX profile, final CP61 selected
`installed-g1-cp61-unexpected-strict-source-range-runtime/bin/cxc`,
one actual native compile with exact canonical entry diagnostic
flags. Prior errno lexer location crossed; next actual refusal
`third_party/include/nlohmann/json.hpp:9940:20`, undeclared
`std::back_inserter(result)` in BSON cstring reader.
Actual rc1 4.197680923s, complete one diagnostic, zero omitted,
zero native links, no object/target; no unexpected process or
external connection in recorded trace. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp62-json-errno/`.
Existing errno runtime tests not repeated and no separate provider
or new SDK; only actual causal include-order crossing proved.
No JSON or full Native Strict product acceptance.
