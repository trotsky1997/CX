# S40 G1: exact single selected runtime component request

CP105 isolated one source expression, actual original CP104 Strict
entry raw /evidence/S40/receipts/cx-entry-selected-g1-cp104-descriptor-typed-row-paths
refused native_sdk_discovery.hpp35:8..16 invalid comparison; actual
const vector<string> lvalue vs same vector prvalue, from comparison
requested==Strings{"freestanding-runtime"}. The branch only tests a
single exact requested component, not arbitrary vectors. Replace
solely with requested.size()==1 && requested[0]=="freestanding-runtime".
Count checked before element access, selected owning string comparison
with literal is actual counted content, catches prefix/suffix/embedded
NUL/high and different case. No temporary vector/string, no allocation
from predicate, no copy or coercion; existing component closure return
and all other duplicate/profile/mixed rejection logic unchanged.
No SDK/generic vector<string> operator, no new compatibility API.

Actual separate unit uses same real predicate and genuine selected
string/vector owners. Source runner confirms precise production
branch and existing duplicate restriction; not whole discovery or
profile validation. Reserve two actual string slots80B, two string
owners32 capacity (33B including terminator) once; 9 distinct single
cases 16 repeats each (exact, empty, shorter, longer prefix/suffix,
case, embedded NUL, high byte, other), actual counted contents and
stable pointers/capacity; empty vector before/after, two owners
duplicate/mixed/reversed/empty second, restored single. Planned
144 repeated checks, 17 accepts/134 rejects total, actual two moved
owners preserved. Map ledger must be exactly three successful paired
allocations of explicit payloads80/33/33 plus same observed overhead;
no predicate allocation or extra owner. Genuine typed/dependency/
diagnostics/stats, actual ELF/nm/relocation/machine, internal link
and target42, genuine Strict refusal. No old vector comparison replay
(actual CP104 refusal retained), no other SDK or original main
until actual direct4 pass and separate root grant. No whole profile,
ownership/ABI/Strict or self-bootstrap admission. Not executed yet.

## CP105 actual direct

Matching immutable verified CP104 selected SDK, actual direct4/4
FULL PASS outer7.727s, raw /evidence/S40/receipts/native-sdk-single-runtime-direct.
Compile3.569158432s/internal link1.559867829s/target42 .037862997s/
Strict refusal1.804994033s. Actual 151 predicate queries (144 repeated
single cases), 17 accepted/134 refused incl NUL/high/count/case/prefix/
suffix/empty/multi/duplicate, stable owner pointer/capacity/content.
Exactly three physical paired mmap/munmap119/72/72B (263B total,
payload80/33/33 plus 39B actual overhead), no query allocation.
Actual dependencies46 identities/169393B/381 probes, ELF49688B,
86 functions/2158 LowIR/1846 MIR/11789 code bytes, internal link10obj
1538 relocations/41072B image. Actual typed/diagnostics accepted,
Strict genuine CXN0001 unsupported refused/no object. Trace2103399B
across4, no target file/network/worker actions. No whole native
profile validator, generic vector equality/ownership/ABI/Strict
admission. Original main not yet executed, separate root grant.

## CP105 actual original entry

Separate root authorized one exact prior C++29 Strict entry-only
compile, same verified installed CP104 and current actual one-element
source change, prior flags and safety option unchanged/no typed sidecar.
Raw /evidence/S40/receipts/cx-entry-selected-g1-cp105-sdk-single-runtime.
Actual rc1 4.523646043s outer4.657s, one complete semantic diagnostic
zero omitted, prior native_sdk_discovery.hpp35 comparison crossed
to native_sdk_discovery.hpp85:32..33 no member of that name.
Trace1489B, one Native compile/zero links, no unexpected process or
external connection, no object, safety output (semantic refusal),
plan/build/target or whole product claim. No replay.
