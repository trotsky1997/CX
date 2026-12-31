# S40 G1 CP66: finite true same-base reverse iterator

## Actual causal dependency

Matching CP65 original CX entry crossed std::next and refused
at third_party/include/nlohmann/json.hpp:14334:38 undeclared
std::reverse_iterator<Base>, actual json_reverse_iterator base.
Raw /evidence/S40/receipts/cx-entry-selected-g1-cp65-next,
actual rc1 4.081387893s, complete one diagnostic/zero omitted,
no object/link/target. Actual derived wrapper14334–14418 uses
base iterator_type, constructor from underlying/base, prefix/
postfix ++/--, +=, +/-, difference, index, base() and dereference
for key/value. Actual base iter_impl advertises bidirectional
category but provides array-capable +/-/+=/-= and difference
(14120–14222), object offset paths throw rather than fake array
arithmetic. Existing selected iterator lacks reverse_iterator;
other nonselected CX headers refer to it, not a selected provider.

[reverse.iterator](https://eel.is/c++draft/reverse.iterator)
defines one-past underlying position, actual predecessor
dereference, opposite traversal direction and underlying
arithmetic. Finite selected exact same-base class in existing
<iterator>: genuine selected bidirectional/random category,
actual lvalue reference and native signed difference type.
Default value-initialized base, explicit value constructor,
base() actual copy, dereference/arrow on decremented temporary
underlying iterator (actual pointer or underlying arrow).
Reversed increment/decrement incl post-copy, same-base equality;
actual underlying -=,+,-,+= and reversed difference on demand.
Index actual displaced dereference. Underlying expressions are
not synthesized by adapter when missing; bidirectional selected
map has no arithmetic and fails if invoked, while an array-capable
bidirectional base may provide its real operators without being
relabeled as random access. No explicit displacement negation
in adapter, no new provider/allocation/header count, no cross-
type conversion, ordering/ranges/make_reverse_iterator, proxy
or full standard reverse iterator claim. Live owner/reachable
base/predecessor/genuine dereference remain caller preconditions.

## Planned actual ordinary measurement (not yet run)

True raw pointer including default/null base without dereference,
const pointer, vector pointer adjacency mutation/index/difference,
real ordered map reversed arrow and end/traversal/decrement,
true base positions and equality. Counted cursors over real
initialized array verify actual underlying operation counts:
bidirectional inc1/dec6/add0/sub0/difference0, random inc0/dec3/
add2/sub3/difference1. Genuine dependent derived-wrapper shape
with an actual underlying array-capable bidir cursor, not
fake vendor instantiation, actual derived reference/copy operations
and returned positions, counts inc2/dec3/add1/sub3/difference1.
Actual selected forward_list and packed bool category negatives,
selected map arithmetic negative, and separate Strict dynamic
raw/derived scope refusal; no negative objects/targets. Actual
internal Native compile/link/target42, real typed/dependency,
ELF/machine/relocs, compiler work and physical resource trace.
Matching installed-only positive and original entry causal gate
separately after actual proof. No broader ownership/ABI/Strict
or full self-bootstrap admission. No canonical edits/execution
before CP65 immutable and explicit root/lane6 exclusive grant.

### CP66 actual direct ordinary measurement

Actual first complete 7/7 gate on final selected CP65
`installed-g1-cp65-unexpected-machine-iterator-next-runtime/bin/cxc`,
explicit actual owned wrapper/runtime include roots. Actual compile
3.922579693s, internal link 1.681806240s, target42 0.042216492s,
forward category rc1 1.288874706s, packed category rc1
1.530449588s, map arithmetic rc1 2.286867413s, Strict rc1
1.136545922s. Sum of seven actual action durations 11.889340054s
(not independent outer timing); physical trace bytes 4,320,826.
Raw `/evidence/S40/receipts/native-reverse-iterator-direct/`
contains all actual argv/process traces, typed/dependency/diagnostic
facts, ELF/nm/machine/relocs and actual physical link proof.

Actual complete/cacheable dependency receipt 209,543 input bytes,
62 identities, 324 probes. Object 102,520 bytes, image 49,264
bytes, ten linked objects, 13 archive inputs, 29 decoded/seven
selected members, 1,780 input/1,744 retained relocations, actual
validated inputs/image. Actual 203 retained functions, 4,313
LowIR/3,509 MIR instructions, 22,337 encoded bytes, 265 encode
passes/5,719 visits, 313 relaxation checks, 324 specializations,
1,282 class layout requests/1,256 hits, peak RSS 26,740 KiB.

Actual target verified raw/const pointer and vector access,
reverse position, neighbor mutation, real map arrow/reverse ends;
actual counted operation quintuple inc/dec/add/sub/difference
bidir1/6/0/0/0, random0/3/2/3/1, genuine vendor-shaped derived
array-capable bidir2/3/1/3/1, real derived/base references and
copies and arithmetic. No generic category claim. Actual four
successful map requests and four exact address/extent matching
releases totaling 292 requested bytes in each direction, no
failed maps or selected I/O/network/thread calls.

Actual selected forward_list and packed bool negative at wrapper
52:5 static assertion (real instantiation types preserved);
actual selected map arithmetic refusal at wrapper77:63,
invalid operands to compound assignment, not fabricated movement.
All three rc1/no object. Actual Strict rc1 first CXN0001 at
iterator_core.hpp:7:1 class declaration outside checked fixed
scalar-field object scope, no accepted physical LowIR/machine/
object/ABI. No general lifetime, inheritance/ABI/Strict or full
standard reverse iterator proof. Matching selected installed
positive and sole original causal entry pending separately.

### CP66 matching installed and original causal measurement

Actual matching selected-only positive 3/3
`installed-g1-cp66-unexpected-report-reverse-runtime`:
compile 3.155449585s, internal link 1.589449165s, target42
0.035535623s. Actual 209,543 input bytes/62 identities/520 probes,
complete/cacheable dependencies; iterator wrapper/core physically
in matching selected freestanding-headers SDK, no source overlay.
Actual object102,520 bytes/image49,264 bytes, ten linked objects,
1,780 input/1,744 retained relocations. All counted underlying
operations and real pointer/vector/map/derived checks passed.
Actual four exact successful mappings/releases292 requested bytes;
actual trace 1,435,467 bytes across three actions. Direct negative
controls retained without replay. Raw
`/evidence/S40/receipts/native-reverse-iterator-installed/`.

Actual sole original CX entry crossed the reverse iterator
declaration and refused at
`third_party/include/nlohmann/json.hpp:17524:28`, undeclared
nested-name-specifier `std::is_trivial<CharType>::value` in the
actual binary byte conversion static assertion (size equality
then triviality before memcpy). Actual rc1 3.778928039s,
one complete diagnostic/zero omitted, no object/link/target.
Raw `/evidence/S40/receipts/cx-entry-selected-g1-cp66-reverse/`.
No deeper type trait, runtime memcpy or full Strict self-host
proof inferred from the reverse iterator gate.
