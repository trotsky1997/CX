# S31 Native bounded scalar StaticVec and Ring

The concrete Native public headers `cx/core/scalar_static_vec.hpp`
and `cx/core/scalar_ring.hpp` use the exact same public fixed inline
`cx::ScalarCollectionStorage` (16 int elements). Each exposes a
checked caller-selected logical capacity 0..16; capacity defaults
to16, may be changed while empty, and invalid/in-use requests leave
the container unchanged. Push rejects full without changing size
or replacing any element. Signed logical access rejects negative
and end indices. Pop yields an owning `ScalarResult` with an explicit
out-of-range error on empty. StaticVec pops LIFO, Ring pops FIFO
and maps a proven bounded head/index to the physical slot with at
most one wrap subtraction. No growth, copying of the sequence on
push/pop, allocator, owning heap resource, or borrowed/reference
element surface. Fixed storage initializes all scalar cells once,
so trivial value copying is valid even when logical slots are unused.
Pop logically removes a scalar; it does not pretend to destroy a
nontrivial object or end all physical scalar lifetimes. Owning
container copy/move and value-return observations are independent
of subsequent source mutation and slot reuse. This current concrete
Native subset does not claim arbitrary capacities, nontrivial
element construction/destruction, or generic container Strict
proof. Historical standard-library-dependent generic Core source
is not the admitted current installed Native SDK API.

Current direct Strict proof is the same real production array alias,
fixed local explicit initialization, constant physical indexed
reads/writes. Logical size/head state and runtime checked methods
are separately executed by ordinary Native; no claim arbitrary
runtime bounds, pointer provenance or full generic proof.

WG21 working draft [dcl.array](https://eel.is/c++draft/dcl.array),
[expr.sub](https://eel.is/c++draft/expr.sub) and
[basic.life](https://eel.is/c++draft/basic.life) provide the array
extent, subscript and object lifetime model. The inline-storage
design follows the relevant fixed-capacity principle in
[inplace.vector.overview](https://eel.is/c++draft/inplace.vector.overview),
not the whole standard container API or its exception policy.

The ordinary actual unit covers all 17 logical capacities, every
fill/drain and indexed observation (real executable counters272 each
for pushes/reads/pops, 34 each for full and empty refusal, and physical
object size guards), full/empty/invalid capacity
refusal, wrap and independent owning copy/move/removal across
mutation. Separate direct Strict fixtures use the exact production
array type, selected in-range physical cells, and reject literal
one-past, negative and unproved runtime index. ## Actual final Native acceptance

First full shared artifact gate rc0, full wslc strace. Pure observer
2/2 (0.092703753 s outer). The instrumented independent Native
workflow took 1.2722506030004297 s inner and 1.352642706 s outer
(not a comparative benchmark).

Direct Strict actual production array alias: alias/layout/lifetime
checks1/1/1, bounds4, reads3, writes1, exact physical regions16;
functions1, unsafe0/errors0, CFG nodes55, validatedLowIR true,
machine functions1/instructions27, ET_REL2536 B. Actual internal
Native link objects2/relocations10, runtime request1/built1,
EH0/RTTI0, ET_EXEC4096 B/entry4194720; actual execution42.
Each restored positive produced the same real selected proof counts.

The same-path one-past and negative constant indices each refused
CX3001 at main.cpp:4:12, unsupported false, "constant array index
is outside checked extent"; the runtime parameter index refused
CX3003 at 4:12, unsupported true, "array index lacks a proved
constant bound". All three rejected reports retained alias/layout/
lifetime1/1/1 but bounds/read/write/physical0; no fresh object,
no link or target execution, previous bytes unchanged, and
each restored original actually compiled, internally linked and ran42.

Ordinary Native wrapper unit used actual Course .obj, ET_REL
14952 B and linked ET_EXEC12288 B/entry4198512, objects3/
relocations230, runtime requests10/hits3/built7/EH2/RTTI1 (the
checked Result accessor contributes exception machinery). Actual
target exit42 after runtime counters validated 272 pushes/reads/
pops each across capacities0..16 and 34 full/empty refusals each,
actual inline size checks 16/18/19 ints for shared storage/StaticVec/
Ring, distinct LIFO/FIFO/wrap, independent copy/move and retained
owning popped result. No allocation-free exception transport or
general nontrivial element lifecycle claim.

Actual trace totals: 18 audited invocations, eight Native compiles
(five accepted, three rejected), five internal links, five actual
target executions all42; no fallback. These are independent
measurements from the final shared compiler and SDK, not synthetic
coverage or additional compiler-build work.

Reproduce:

    python3 tests/s31_native_scalar_collections_observe_unit.py
    python3 tests/s31_native_scalar_collections_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
