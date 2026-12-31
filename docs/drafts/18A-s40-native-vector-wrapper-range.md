# S40 G1: selected foreign const wrapper range construction

CP96 isolated source-first proposal. Actual prior CP95 vendor receipt
/evidence/S40/receipts/native-descriptor-text-member-context-cp95
identified T=basic_json and U=detail::json_ref<the same basic_json> in
owner<T>::copy_at<U>; compile refused, no object. The CP95 exact
same-type guard is correct for ordinary copy, not relaxed here.
Actual json_ref holds a mutable owned value or a const borrowed pointer.
Its const moved_or_copied returns a genuine moved owned value or copies
the borrowed value; the selected basic_json converting constructor
delegates to this actual value. Array initializer-list construction
passes a real const json_ref pointer range. This is not a source rollback
or immutable-source guarantee.

Keep same-element and selected char-string constructor/assign/insert
paths intact, including copy_at and copy_value exact type checks.
Only a separate vector range constructor branch for foreign const U*
with exact U::value_type=T and actual __is_constructible(T,const U&)
is admitted. No generic range/conversion, volatile/nonconst foreign
ranges, cross-type pointer deduction, broader allocator or bool support.
Same-array/reachable live pointer and representable difference ordinary
preconditions; exact empty/null pair permitted. Existing count and
max_size checks, complete element/alignment/nonthrowing move/destruction
guard before any operation. A staged owner reserves exactly n using
existing checked allocation, directly constructs actual T(*first) in
vacant aligned storage, and increments the live prefix only after actual
construction succeeds. Publish via swap only after all success. On
failure, actual staged destructor destroys only completed prefix and
releases backing storage; unsuccessful slot is never live. A wrapper
may mutate/transfer its own value even through const access. Prior
successful source effects are retained on subsequent failure, no source
rollback. Allocation failure behavior uses existing bad_alloc and
length policy; no extra large allocation stress on unchanged allocator.
See C++ draft [vector.cons] and [container.requirements.general] for
construction requirements; this finite selected SDK is not full std.

Source guard audit keeps 49 vector public body guards, adds exactly one
owner public body guard (28), retains 2 complete free functions and 2
shape guards. Both affected previous audit runners updated only their
literal owner guard-occurrence total 29->30; no historical test replay.

Planned actual direct only, not yet run: ordinary independent Value
owning genuine selected string, const move-only Wrapper with mutable
owner or const borrowed pointer, real runtime constructor (not vendor
substitute). Three ordinary constructed elements (two actual owner
transfers and one independent borrowed copy, counted embedded NUL/high
bytes), independent empty/null pair and affected same-type constructor.
The second range's second actual constructor throws typed length_error,
after a successful first owner transfer; expected no surviving
destination, exact prefix destruction, no source rollback, and later
wrappers untouched. Target checks 5 attempts, 4 completed/destroyed,
3 owned transfers, 1 borrowed copy, 0 live at end. These are fixture
assertions, not observations yet. Ordinary compile, exact dependencies,
typed facts, telemetry, ELF/disassembly, internal link, bounded target
42; actual mmap/munmap exact address/extent ledger including unwind
without guessed allocator overhead. Seven compile-only controls:
wrong/missing value_type, missing constructor, mutable/mixed pointers,
existing assign/insert refuse heterogeneous copies; plus genuine
Strict compile-only fail closed. Direct 11 actions, installed matching
positive only 3. Stop first actual compiler/observer failure. No prior
full positive replay, vendor change/mock, whole lifetime/ABI/Strict
or complete Native self-bootstrap claim, no causal vendor until fresh
matching installed proof and explicit root grant.

## CP96 actual direct

Matching immutable final CP95 selected compiler, actual direct overlay
11/11 PASS outer21.460s, raw
/evidence/S40/receipts/native-vector-wrapper-range-direct.
Compile4.198255764s, internal link1.842425867s, target42 .045881803s.
Actual target all checked fixture assertions passed: 5 attempts,
4 completed/destroyed, 3 owned pointer transfers, one separate counted
borrowed copy, zero live at end, second constructor real typed throw
with completed-prefix release, first moved source not rolled back,
untouched later wrappers, empty null range and affected same-element
constructor. No external file/network/worker actions. Exact physical
12 successful/released maps, extents56,56,56,183,56,56,56,56,183,96,72,47
(973B mapped/released), matched addresses, includes actual exception
path; no guessed allocator overhead. Source audit observed 28+2+49=79
complete guards, two shape guards, prior exact guards intact.
Actual dependency identities48/176806B/193 probes, object70256B,
128 functions/2939 LowIR/2360 MIR/13714 code bytes. Internal link
10 objects/1693 relocations/41072B image, actual EH2 members, SDK
stdexcept1 member, TLS startup/thread state present. No generalized
physical ownership/ABI/Strict proof inferred.

Actual wrong-value-type/missing-ctor/missing-value-type/mutable pointer
controls rc1 exact new constructor assertion451:13..25, mixed pointer
control actual no viable at3:68. Assign/insert controls actual exact
existing copy_at assertion109:13..25 and actual typed owner<Value> /
Wrapper note. Strict CXN0001 unsupported rc1, no object. All eight
refusals preserved and not run, raw trace extent7342835B for all11.
No vendor or installed positive executed in this direct gate.

## CP96 matching installed and sole real vendor causal

Matching fresh CP96 SDK selected positive only3/3 actual PASS,
compile4.181423433s/link1.985773475s/target42 .087614117s raw
/evidence/S40/receipts/native-vector-wrapper-range-installed.
Actual installed dependency identities48/176806B/403 probes, object
70256B, 10obj1693reloc41072B internal image, same twelve paired mapping
extents973B. No old negative replay.

Sole real CP84 vendor fixture actual new matching causal raw
/evidence/S40/receipts/native-descriptor-text-wrapper-range-cp96:
rc1 5.153163134s, trace766406B, exact diagnostic "native typed facts
entity identity budget exceeded". Prior copy_at assertion not emitted.
This is an instrumentation budget refusal, not a demonstrated ordinary
object/codegen success or new source semantic diagnostic. Actual command
explicitly requested --typed-facts alongside dependency/diagnostics
and stats; only diagnostic/trace/actual action receipts retained. No
object, dependency or typed sidecar, link, target, Strict or original
main. Do not infer successful compilation or evade requested evidence
by silently dropping instrumentation or increasing the budget.
