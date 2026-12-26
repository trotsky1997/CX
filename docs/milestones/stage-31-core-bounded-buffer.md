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

Pending one actual shared compiler candidate; measured results will be
recorded from the real direct unit and actual CLI process receipts, not
estimated.
