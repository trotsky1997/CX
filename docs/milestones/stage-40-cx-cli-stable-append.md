# S40 CP36: actual CLI stable append declaration owner

The real previous original CX Native main crossed the private image stream
dependency, then stopped at arguments.hpp:4:2 <deque>, via main.cpp:9 (actual
2.920298377 s, rc1, no object, link or target). Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp35-image-private.

Actual CLI registration requires stable Field* and Command* while adding
further records, insertion order traversal, and command count. It does not use
random access, double-ended mutation, copy or move. A relocating vector is
incorrect for existing Field::needs/excludes and returned Command pointers.
The existing broad freestanding deque also requires unrelated ranges and
shared ownership facilities; it is not admitted by this dependency slice.

Replace precisely the two CLI declaration owners with private StableAppend<T>.
It owns the existing genuine std::forward_list nodes and a private live tail
iterator from that same owner, starts at before_begin, exposes no caller
position, and advances tail and count only after successful existing guarded
emplacement. Copy and move of this owner are deleted because its identity is
part of the pointer lifetime contract. There is no removal, external iterator
insertion, new allocation algorithm or full deque facade. Work is one
guarded allocation/link per actual appended record and O(1) tail advancement;
ordered traversal is O(n). No up-front allocation or scope cap introduced.

The selected forward_list grants friendship only to the matching
cx::cli::StableAppend<T>; existing emplace_after remains private, and the old
unrelated caller negative stays unchanged. Hosted source uses the same
StableAppend implementation with the real standard member. This is ordinary
selected ownership, not arbitrary raw cursor/lifetime Strict proof. No
foreign/stale pointer safety assertion, generic forward_list API widening,
host fallback or selected header-count change.

The direct actual Native fixture uses the real role with noncopyable/nonmovable
nodes, 33 successful construction/destruction pairs, one typed rejected
construction, insertion order and retained predecessor/first links, including
after the failed attempt. It instruments actual dependency identities,
compile/link physical output and ownership syscalls. It also retests the
changed private access boundary (the same unrelated emplace_after negative)
and precise unproved Strict refusal. Matching installed positive only after
the selected unchanged-count header is carried by the next coherent candidate.

Actual hosted tests/cli_destinations.cpp now uses the actual production
Catalog, Command and Field classes: 33 ordered commands, 52 ordered appended
fields including recovery after a rejected declaration, stable earlier
addresses and actual needs pointer/parse status107. Existing bounds/Path
destination controls remain. Targeted actual current arguments.cpp and
path_conversion.cpp (if necessary) plus fixture, asserts enabled; not a
full CX rebuild or Native selfhost. The original main may then be compiled
once with the matching selected candidate for the next concrete frontier.
Actual direct and hosted targeted results below; matching installed result below. No throughput claim.

## Direct source gate initial observation

First actual Native compile refused overlay/cx/forward_list.hpp:8:2,
include file not found (quoted linked_container.hpp sibling). Raw
/evidence/S40/receipts/cli-stable-append-source; no object/link/target.
The test overlay now also links the already verified installed physical
cx/linked_container.hpp sibling, not a substitute or copied implementation.
The production friend/role sources are unchanged; corrected actual gate below.

First compile rc1 in 0.433853939 s.

## Corrected actual Native direct and hosted results

Raw /evidence/S40/receipts/cli-stable-append-source-sibling: all five actual actions passed their expected outcome. The
selected CP35 compiler consumed the exact project-owned role and changed
friend header, plus previously verified installed sibling. Compile
0.624451252 s, 41208B ELF object and 22 input identities. Internal Native link
0.257642420 s, 8 objects, 653 relocations, 20592B physical image,
validated inputs/image, selected real memory archive 1/1 decoded/selected,
EH2, RTTI1. Target42 0.071192710 s, 33 constructed/destroyed/stable
links and one rejected typed construction; observed 35 exact mmap/munmap
pairs, zero remaining. No allocation-arena residue. Private unrelated caller
actual rc1 0.435076333 s (position_unavailable.cpp:3:37 inaccessible member),
Strict same-source actual rc1 0.969591257 s (class outside checked scalar scope),
both no object. No broad iterator or Strict proof.

Actual targeted hosted production source test raw /evidence/S40/receipts/cli-stable-append-maintenance:
- fixture: 3.275270452 s, 219424B actual object, rc0.
- arguments: 3.511764804 s, 404728B actual object, rc0.
- path_conversion: 2.092975152 s, 378688B actual object, rc0.
- Link 1.297054064 s, 381440B; target rc0 0.007690459 s.

Assertions enabled (-UNDEBUG), no PCH, all real ordered 33 commands and
52 fields/rollback/stable pointer/needs-status107 controls passed. This is
local maintenance verification, not the Native CX product or a completed
self-bootstrap generation. Matching installed positive below.

## Matching selected installed positive

Raw /evidence/S40/receipts/cli-stable-append-installed; actual source/installed forward_list material equality retained in
/evidence/S40/receipts/cp36-selected-install/forward-list-physical.json. No overlay, no repeat of the private/Strict or hosted controls.
Actual compile 1.109446589 s, 41208B object/23 input identities;
internal link 0.435728007 s, 8 objects/653 relocations, 20592B image,
validated physical inputs/image, memory 1/1, EH2/RTTI1; target42
0.113174789 s with 33 matched construction/destruction/stable links,
one rejected construction and 35 exact mapping/release pairs, no residue. Real
installed selected role only; no complete CX Native product proof.

## Actual original CX main frontier

One causal original source compile on matching CP36 selected CXC crossed the
prior <deque> blocker, then stopped at arguments.hpp:6:2 <variant>, via
main.cpp:9. Actual 3.226648001 s, rc1, no object, link or target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp36-stable-append.
No full CX Native product or generation claim.
