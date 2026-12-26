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
one-past, negative and unproved runtime index. Actual final
shared compiler/link/target measurements pending.

Reproduce:

    python3 tests/s31_native_scalar_collections_observe_unit.py
    python3 tests/s31_native_scalar_collections_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
