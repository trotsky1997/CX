# S40 G1 CP61: actual selected member and array iterator range access

## Causal dependency

Matching CP60 actual original CX entry crossed prior std::advance and
refused at third_party/include/nlohmann/json.hpp:6926:44, no viable
function for string_input_adapter_type =
decltype(input_adapter(std::declval<std::string>())). Actual raw
/evidence/S40/receipts/cx-entry-selected-g1-cp60-advance. The original
vendor path 6899–6922 imports std::begin/end and selects a
container_input_adapter_factory partial with its own make_void
alias (255–269), declval<ContainerType>() begin/end comma expression,
then a nested adapter_type from the real two-iterator overload.
The selected SDK already resolves begin/end names from its true
initializer_list overloads; no viable container candidate exists.
The actual owned basic_string mutable and const begin/end at
native_char_string.hpp115–120 return real char*/const char*, and
the rvalue in an unevaluated expression must be able to select the
const owner overload. This does not prove the original deeper
dependent expression or vendor adapter until actual compile.

[iterator.range](https://eel.is/c++draft/iterator.range) specifies
member range access with a trailing member-expression return type
and actual built-in array overloads. Exact selected <iterator> only,
same header identity/count and no provider/archive, adds mutable C&
and const C& begin/end, with real trailing decltype(member()) SFINAE
and ordinary runtime call to actual members. No unconstrained dummy
or ADL fallback. Existing initializer_list-specific declarations
remain unchanged. Also bounded array overloads use actual deduced
T(&)[N], end owner+N incl const T. Actual CX consumers of array
range access include editor_cxtsp_readonly.cpp72 and
capnp_model_schema.hpp191; actual CXC native_strict_machine.cpp352
and aarch64/assembler.cpp205/288 etc. No vendor or other source edits.

Actual owner/range lifetime, valid traversal/extent/invalidation
and ownership transfer remain ordinary caller preconditions; const
overload acceptance of an owning temporary in decltype is a real
type-only operation, not an endorsement of dangling runtime views.

## Planned actual measurements (not yet run)

Actual fixture uses true selected std::string: unevaluated mutable,
const and rvalue begin/end identity, a distinct dependent factory
with its own Void helper, comma expression partial specialization
and nested adapter return/call. Actual runtime consumes original
string via const pointers, validates byte sum and empty adapter.
Real mutable and const arrays and selected vector, map, packed
Boolean and existing initializer_list range endpoints and identity
checked. Real negative missing member and missing second member
adapter substitution; no object or runtime. Actual Strict dynamic
raw pointer bound refusal, no ownership/ABI claim. Explicit source
wrapper/core overlay for direct actual compile, dependency/typed/ELF
machine and physical internal link/run42; selected-only positive
after matching package (no repeated negatives); actual mapping/release
trace and compiler counters. If a dependent return/SFINAE front-end
failure remains, preserve its exact real receipt and stop, no fake
specialization or direct alternate vendor path. No claim full C++
range/iterator library, full runtime Strict or self-bootstrap.
No canonical edits/actual execution before CP60 immutable and root
approval plus exclusive actual slot.

### CP61 actual direct ordinary measurement

Actual first complete direct gate 6/6 on final CP60
`installed-g1-cp60-fieldwise-route-rfind-advance-runtime/bin/cxc`,
explicit owned wrapper/runtime include roots. Actual compile
3.353877584s, internal link 1.717538884s, target42 0.057097455s,
missing begin rc1 1.957869848s, missing end rc1 1.188333631s,
Strict rc1 1.103606332s. Sum of six action durations 9.378323734s
(not independent outer timing); actual process trace bytes 3,424,287.
Raw `/evidence/S40/receipts/native-iterator-range-direct/` preserves
every argv and process trace, typed/dependency/diagnostic facts, ELF,
nm, machine/relocations and actual link proof.

Actual complete/cacheable accepted dependency receipt 202,658
input bytes, 63 identities, 333 probes. Object 87,248 bytes, image
45,168 bytes, ten linked objects, 13 archive inputs, 29 decoded/seven
selected members, actual 1,601 input/1,565 retained relocations,
validated physical inputs/image. Actual 188 retained functions,
3,696 LowIR/3,044 MIR instructions, 16,560 code bytes, 265 encoding
passes/5,084 visits, 302 relaxation checks, 349 specializations,
889 class layout requests/866 hits, peak RSS 25,724 KiB.
Actual target checked seven compile-time type identities, including
rvalue string const-pointer and dependent nested adapter result, real
owned string byte sum 705 and empty adapter, true mutable/const
array extent/member semantics, vector/map/packed Boolean mutations
and endpoints and both initializer_list accesses. Six successful
actual mappings and six matching releases, 385 requested bytes
in each direction; no failed maps or selected I/O/thread/network
calls. No fake begin/end return, no allocation baseline.

Missing-member compile actual complete diagnostics at
missing-begin.cpp:4:22 and missing-end.cpp:6:32, both no viable call
and no object. Actual Strict CXN0001 begins at selected existing
iterator_core.hpp:7:1 class outside checked fixed scalar-field
scope, no object/physical accepted proof. No generic runtime range
lifetime claim, no full standard range library; conditional noexcept
for general selected member overloads and availability from every
standard header not claimed. Matching selected SDK installation and
original CX main causal probe remain separate pending actions.

### CP61 matching selected install and original causal frontier

Actual matching installed-only gate 3/3 on
`installed-g1-cp61-unexpected-strict-source-range-runtime`. Compile
8.979371202s, internal link 3.762371601s, target42 0.089775219s.
Actual 202,658 input bytes/63 identities/535 probes, complete and
cacheable accepted ordinary receipt. Iterator wrapper and core each
physical under the selected freestanding-headers SDK directory;
no source overlay. Actual object 87,248 bytes, image 45,168 bytes,
ten linked objects, 1,601 input/1,565 retained relocations.
Actual member/array/dependent result and real owner checks passed,
six exact successful mappings/releases of 385 total requested bytes.
Physical trace bytes 1,429,716 for those three actions. Direct
negative controls retained without rerun. Raw
`/evidence/S40/receipts/native-iterator-range-installed/`.

Actual sole original main crossed the prior string_input_adapter_type
call and refused at `third_party/include/nlohmann/json.hpp:8250:9`,
undeclared `errno` at the real number lexer `errno = 0;` before
integer conversion. Actual rc1 4.333399932s, one complete diagnostic
zero omitted, no object/link/target. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp61-range/`.
No unresolved number conversion or other broader SDK feature is
claimed supported by this bounded range gate. Full Native Strict
self-host remains false.
