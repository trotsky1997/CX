# S40 G1 CP90: selected ordered range move

CP89 actual matching real vendor descriptor fixture crosses add_pointer
to json.hpp20498:21..23, no viable call rc1 5.004254780s, no object,
link/target; raw native-descriptor-text-add-pointer-cp89. Exact
std::move(array->begin(),array->end(),std::back_inserter(stack))
in json_value::destroy (also real array-child call at20521). Source
array_t actual vector<basic_json>, destination distinct stack owner.
Selected algorithm primitives provide copy, no three-argument move;
existing utility one-argument move is an actual cast.
Standard https://eel.is/c++draft/alg.move : ordered move assignment
through output iterator on valid source range and sufficient destination.
No claim caller lifetimes, arbitrary overlap, invalid iterators,
concurrent access, parallel/ranges/backward move or full standard.

Exact CXC algorithm_primitives.hpp and selected algorithm using addition,
conventional loop *out=cx::rt::move(*first); ++out; then ++first,
return output end. Requires live reachable input, sufficient writable
output or valid distinct append owner, no invalidation of the source.
Does not allocate itself, clear/erase source or move raw bytes. Actual
throwing output retains whatever completed prefix exists; no fake
transaction/rollback or hidden copy. Existing one-arg cast unchanged.

Planned actual test not run: move-only raw distinct arrays (3 move
assignments, zero move constructors during range, actual source moved
sentinels/returned output end, empty unchanged). Real vector<string>
to distinct reserved vector via selected back_inserter, 3 original
owner pointer transfers and exact counted NUL/high bytes, destination
returned adapter takes one further single-arg move from live spare,
selected moved-from owners remain valid; source vector size preserved.
Actual ThrowingOut typed length_error on second attempt, completed
one prefix move, first source sentinel, second/third remain unchanged.
No retry after deliberate throw. No mock JSON/provider or copied
algorithm substitute. Actual selected typed/dependency/ELF/MIR/physical
trace and Native link/target42, matched maps/releases include actual
owners and actual EH resource costs, no predicted allocation count
or synthetic efficiency. Two genuine nonmovable/const-output refusal
controls and Strict failclosed. Installed positive only after actual
direct pass; genuine vendor fixture only after matching and root grant.
No full JSON closure or Strict self-bootstrap.

## CP90 actual first direct gate

Actual6/6 PASS immutable CP89 selected runtime with approved two header
deltas. Raw /evidence/S40/receipts/native-range-move-direct. Outer8.402s,
compile2.868761033s/link1.640895312s/target42 .042531333s.
Actual raw move-only 3 move assignments, no move constructions during
raw range, returned end and empty range unchanged. Actual distinct
vector owners,3 string pointer transfers including counted NUL/high,
returned append adapter transfers one spare owner via existing one-arg
cast, all retained owner pointers/order and source vector size. Real
typed length_error second attempt: one completed prefix move, first
source moved sentinel, remaining two unchanged; no retry or rollback.
Physical 8 maps/releases:159,199,56,56,56,56,96,74B extents752B total
matched (two vector owner buffers/four string buffers and actual
exception resource path; no arbitrary per-call allocation inference).
No target external I/O, no standalone algorithm allocation.

Actual50 input identities190304B/264 path probes, obj53400B/image41072B,
10 linked objects1567 validated input relocations; actual ordinary
telemetry97 functions/2163 LowIR/1824 MIR instructions11254 code bytes,
492 compiler-reported relocations. Total six action trace3498548B.
Real nonmovable refusal "use of a deleted function", const output
"assignment to something that is not a modifiable lvalue", both in
actual algorithm_primitives.hpp110 actual assignment, rc1
1.043577467/.973698374s; Strict CXN0001 unsupported rc1 1.254722158s.
No negative object. Matching installed verification separate, no
vendor causal/original-main run or wider ownership/Strict admission.

## CP90 matching installed + actual vendor causal frontier

Matching installed positive actual3/3 PASS no source overlay, raw
/evidence/S40/receipts/native-range-move-installed. Compile2.746063816s/
link1.532443558s/target42 .047870510s. 50 input identities190304B/
430 probes,obj53400/image41072,10 objects1567 validated relocations,
actual8 map/release extents752B matched, trace1425681B. Raw output,
distinct owner transfers/returned adapter and typed throw partial-prefix
controls verified; negatives not replayed.

Sole actual previously refused real vendor descriptor fixture with
matching selected SDK, raw /evidence/S40/receipts/native-descriptor-text-range-move-cp90.
Actual ordinary semantic rc1 5.314294960s trace766758B, one complete
diagnostic zero omitted, json.hpp3109:15..21 "no member of that name"
on s.replace(pos,f.size(),t) in replace_substring. Crossed previous
actual range move at20498. No object/typed/dependency outputs, link,
target, Strict or original-main replay. CP84 descriptor fixture remains
incomplete, no full vendor/JSON parser/Native Strict closure.
