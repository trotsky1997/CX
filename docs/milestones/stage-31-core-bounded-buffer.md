# S31 - Resource-associated bounded scalar Buffer

## Scope and production contracts

The public cx::BoundedBuffer<Capacity, Resource> owns one fixed maximum
contiguous block of scalar int values, 1 through 4096 cells. It uses
the actual S30 ResourceOwner policy, not a host std::pmr proxy or a
dynamic pointer allowance in Strict. BoundedBufferBlock<4> uses the
actual public cx::ScalarBufferStorage type (int[4]), not a test-only
representation. Existing host byte Buffer and the later byte and text
pipeline are outside this stage.

The logical prefix starts empty. Invalid capacity/index operations return
false without allocation or mutation; an invalid read does not modify
its output. A first successful append or growing resize acquires one
block; null or throwing acquisition preserves the previous logical
state. The resource must return a fresh exclusive block and unwind its
own failed acquisition. Lifetime starts at block construction, but only
the written logical prefix is accessible. A shrink or clear makes old
cells inaccessible; growth explicitly initializes each newly exposed cell.
Clear/resize within capacity reuse the same block; reset releases exactly
once. Move transfers both resource association and allocation without
allocating, makes the source empty, and retains its ability to reacquire
from its original resource. Resource must outlive every associated buffer.
Reads copy into a caller-owned scalar, writes accept a value, and no raw
cell pointer, escaping view, or unchecked subscript is exposed.

## Native proof and test boundary

The genuine CXC Strict fixed-array subset checks the actual public alias,
full braced local initialization, constant typed in-range subscript,
and independently lowered physical slot/element region. Definite OOB,
dynamic unproved index, uninitialized region, and local reference escape
are compiled as controlled negatives, never executed, and must not
publish object output. This narrow proof is not certification of the
heap owner, generic dynamic indexing, or arbitrary pointer/reference
arithmetic. The full ordinary resource wrapper uses genuine Native
Course .obj exception and internal linking route; it does not claim
Strict. Its actual runtime checks capacity, append, fill, shrink,
clear/reuse, null/throw rollback, distinct resources, move transfer,
reset/reacquisition and exact allocation/release counts. A separate
normal host reference test covers capacity 7 and 1 in addition to
the actual ordinary capacity 4 fixture. It is not Native evidence.

Official language contracts: [dcl.array](https://eel.is/c++draft/dcl.array)
defines the contiguous array element range; [expr.sub](https://eel.is/c++draft/expr.sub)
defines built-in subscript and [basic.life](https://eel.is/c++draft/basic.life)
separates storage, object and member lifetime. The implementation bounds
its own logical prefix before indexing and does not infer a loan proof
from storage presence. No standard-library compatibility or later byte,
text, sequence-container, or generic allocator scope is claimed.

## Evidence

All 10 actual Native process checks passed in 0.212693943 s on the
shared candidate. The Strict public alias was accepted with unsafe=0,
errors=0, one alias/layout/lifetime check each, two bounds checks, one
read and one write, four physical element regions, and a 2368-byte
object. Actual compile/link/execute took 6.798917/4.537662/0.695332 ms;
internal cxclinker validated two objects and ten relocations, published
a 4096-byte executable, and the executable returned 42.

The four actual rejection fixtures published no objects or physical
regions. Definite bounds CX3001 at 4:12 and local reference escape
CX2004 at 4:12 were actual rule violations, not unsupported guesses.
Dynamic index CX3003 at 4:12, uninitialized array CXN0001 at 3:5
and 4:12, and the separate reference-return shape CXN0001 at 2:1
were explicitly unproved scope findings. No negative was executed.

The ordinary Native Course .obj resource wrapper compiled in
14.024549 ms, internally linked in 8.885928 ms, and ran to exit 42
in 1.089694 ms. Actual link validated three objects, 277 relocations,
a 16384-byte image, 20 runtime member requests, eight built members
including two EH members. The executable returns 42 only after the
real ledger checks three allocations/releases on the adopted resource
and one allocation/release on the other, one null rejection, one
rolled-back throw, and the exact checked values, capacity and move
behavior. This is ordinary Native execution, not a Strict heap proof.

A separate host reference unit compiled in 0.243057119 s and executed
in 7.190337 ms; actual counted ledger allocations=4/releases=4,
rejected=1/rollbacks=1 (plus an independent capacity-one heap case).
The host test is not Native evidence. The actual process receipts are
retained separately in the S31 buffer receipt directory. No additional
compiler build or redundant test run was needed.
