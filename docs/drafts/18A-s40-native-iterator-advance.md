# S40 G1 CP60: finite selected signed iterator advance

## Actual dependency and scope

CP58 matching original CX entry failed exactly
third_party/include/nlohmann/json.hpp:6632:13 (undeclared std::advance),
raw /evidence/S40/receipts/cx-entry-selected-g1-cp58-packed-bool.
The real adapter reads bounded-by-end input and advances once at
6632 and 6649. The same real vendor iter_impl uses positive and
negative one-step displacement on object and array iterators at
13910/13916/13961/13967, and signed difference_type array displacement
at 14121. Actual support/cx/model/capnp_dynamic_list_edit.cpp:96
also uses its iterator difference_type. No vendor source edits.

The existing selected iterator_core owns genuine input/forward/
bidirectional/random-access tags and iterator_traits; pointer trait
difference is native signed pointer subtraction type. The existing
algorithm_primitives::advance_forward is a nonnegative unsigned
extent helper and not a signed category operation. Do not misrepresent
it as bidirectional support.

[iterator.operations](https://eel.is/c++draft/iterator.operations)
specifies linear increment/decrement for non-random iterators and
constant-time displacement for random access; negative displacement
requires bidirectional traversal. Here the finite owned implementation
admits exactly the four selected category identities, genuine signed
pointer difference type, and signed int or pointer difference input
(which both convert exactly). Reject unknown category, unsigned or
other distance, and other difference type at compile time. Input/
forward negative uses the current Native contract trap before any
iterator mutation; not silent no-op. Bidirectional loop counts
positive and negative distances without negating the signed minimum.
Random access invokes exactly one += for nonzero. Zero invokes no
iterator operation, including zero on a null pointer. Live owner,
reachable bounds, valid dereference/proxy and mutation/invalidation
remain caller preconditions, not generic safety proof. No generic
iterator/category inference, new physical header, provider or archive;
the existing selected iterator wrapper exports this exact function.

## Planned actual ordinary gate (not yet measured)

Four real counted test cursors over a real 32-element array assert
actual ++/--/+= calls: input 7/0/0, forward 13/0/0, bidirectional
11/7/0, random-access 0/0/2, with zero operations at displacement 0.
Exact final positions are asserted independently, including reverse
routing; no timing-derived complexity guess. Real const character
pointer and string iterator, ordinary vector array pointer (including
end and back), real ordered map cursor including decrement from
end, actual packed Boolean forward and const iterators across byte
boundaries preserve adjacent bits and logical end. Negative input
displacement conditional in same actual image is a distinct process
with no owner allocations and expected real trap; core dump disabled
only in the runner process. Two actual compile-only static assertion
negatives on distance/category, one actual Strict dynamic raw pointer
refusal; no objects, no runtime for compile negatives. Explicit actual
source overlay for direct gate, matching selected installed positive
only after package; no repeat prior bool failure controls. Internal
Native compile/link, actual typed/dependency facts, ELF and physical
relocs/machine, actual trace and release matching. No claim of full
standard library or general Strict iterator ownership/lifetime, no
full Native Strict self-bootstrap admission. No actual execution
before CP59 immutable and explicit root/lane6 exclusive grant.

### CP60 actual direct ordinary gate (matching final CP59)

Actual first full direct gate passed 7/7 with final
`installed-g1-cp59-unexpected-fieldwise-ordinary-runtime/bin/cxc`,
explicit owned wrapper and runtime include roots. Raw
`/evidence/S40/receipts/native-iterator-advance-direct/` contains
actual argv/process traces, typed/diagnostic/dependency facts, link
proof, ELF, machine, nm and relocations. Compile 3.298154733s,
internal link 1.499498527s, target42 0.038208905s, distinct invalid
input SIGILL rc-4 0.084225955s, unsigned-distance rc1 1.037330105s,
unknown-category rc1 1.143589953s, Strict rc1 1.665900369s.
Sum of seven actual action durations 8.766908547s, not independent
outer timing; physical trace bytes 3,418,637.

Actual accepted/cacheable/complete dependency facts 201,445 input
bytes, 62 identities, 332 probes. Object 82,632 bytes, image 45,168
bytes, internal link validated inputs/image, ten objects, 13 archive
inputs, 29 decoded/seven selected members, 1,555 input/1,519 retained
relocations. Actual compiler counters: 177 retained functions, 3,945
LowIR and 3,231 MIR instructions, 16,211 encoded bytes, 264 encode
passes/5,366 visits, 361 relaxation checks, 320 specializations,
873 class layout requests/848 hits, peak RSS 25,800 KiB.

Actual target verified exact counted operation triples (increment,
decrement, add): input 7/0/0; forward 13/0/0; bidirectional 11/7/0;
random access 0/0/2, each verified intermediate/final positions and
zero displacement does no operation. Actual pointer/string, ordinary
vector, map incl reverse from end, packed Boolean mutable/const
neighboring bits and end passed all checks. Real normal resource
trace seven successful mappings and seven matching address/extent
releases totaling 473 requested bytes in each direction; no failed
map, I/O/thread/connection activity. Distinct invalid input target
actual trace only exec and SIGILL, no allocation, no I/O, no new
target artifact. Runner-local RLIMIT_CORE zero; kernel trace marks
signal termination as core dumped, with no core file in the task
receipt directory. No system resource limit change.

Both ordinary negatives actually instantiate the intended exact
static assertions native iterator_core.hpp:46:5 (distance) and
49:5 (category), respectively. Strict actual refusal CXN0001 starts
at existing iterator category class declaration7:1, no object or
accepted physical LowIR/machine/object/ABI. Neither broad iterator
lifetime nor runtime Strict proof established. No additional header
or provider; matching selected install and original main causal
probe pending separately.

### CP60 matching installed scope and actual original dependency

Actual selected-only installed gate 3/3 on
`installed-g1-cp60-fieldwise-route-rfind-advance-runtime`: compile
3.946616287s, internal link 2.734068335s, target42 0.068416400s.
Both iterator wrapper/core physical dependencies are selected from
the same SDK freestanding-headers directory, no source overlay.
Actual 201,445 input bytes/62 identities/523 probes, complete and
cacheable ordinary receipt; same actual object 82,632 bytes, image
45,168 bytes, ten objects, 1,555 input/1,519 retained relocations.
Actual seven exact matched normal mappings/releases, 473 requested
bytes mapped/released. All counted operations and true container
checks passed again using selected header paths. Actual trace total
1,418,673 bytes. Direct negative and trap controls were not repeated.
Raw `/evidence/S40/receipts/native-iterator-advance-installed/`.

The sole actual original CX entry then crossed the prior missing
advance call and refused at
`third_party/include/nlohmann/json.hpp:6926:44` (no viable function
for the call) in the actual string_input_adapter_type alias's
input_adapter(std::declval<std::string>()) expression. Actual rc1
3.954154217s, one complete diagnostic, zero omitted, no object,
link or target. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp60-advance/`.
No speculative cause attributed: that separate adapter/overload
dependency remains unresolved. No full runtime Strict or self-host
admission.
