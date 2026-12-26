# S30 Core resource ownership, allocator association and rollback

Scope is general resource policy, not a concrete collection/Buffer
implementation or complete host standard-library PMR. Existing Buffer
and concrete containers remain the next stage. The new
<cx/core/resource_slot.hpp> exposes real caller-owned scalar storage:
a ResourceSlot has one active alternative, vacant or value.
Switching scalar alternatives through assignment starts/ends an actual
union member lifetime; it is not an allocation counter or emulated
heap. In the narrow Native Strict direct local form, the compiler's
actual typed and physical active-member proof must justify every
read/write/merge. Direct release/reacquire can run on the same physical
slot. Reading a released value or a path-dependent unknown active
alternative must reject before any usable object. Neither this slot
nor the proof establishes general allocation or aliased resource safety.

<cx/core/resource.hpp> uses the same actual slot in
ScalarSlotResource: occupancy is independent of the stored scalar,
and an exhausted slot returns null without overwriting its current
object. It releases only the exact associated live address. The
resource cannot be copied/moved; all associated owners must cease
borrowing it before destruction. This is a genuine one-cell allocation
policy over caller-owned storage, not a container, and does not
implicitly allocate elsewhere.

The separate owning ResourceOwner<T, Resource> is move-only and
borrows an explicit resource instance. Its required typed resource
protocol is acquire(args...)->T* (exclusive fresh allocation,
null or exception) and release(T*) noexcept (destroy/release the
same exact allocation). A resource that throws during acquisition
must unwind its own partial work, including allocation rollback,
as a C++ new-expression does. A failed/null acquisition preserves
the previous value and resource; successful replacement publishes
the new pointer then releases the previous allocation. Move construction
and assignment transfer the actual pointer and origin association
without allocating, release any old destination allocation using
its original resource, and empty the source. The moved-from owner is
still associated with its original resource and can acquire again.
Reset removes ownership before releasing; repeated reset is inert.
The resource reference and object pointer are lvalue-only borrows,
not ownership transfer or permission to escape their lifetime. No
implicit fallback to a default allocator or virtual/host PMR is allowed.

HeapResource<T> is a separate explicit provider using real C++
new-expression/delete, with nonthrowing release contract. Allocation
failure and construction exceptions remain real language behavior,
not caught-and-converted into an accepted proof. The owner wrapper
provides strong replacement against resource failure/throw; it does
not claim a proof of arbitrary third-party allocator internals,
memory_resource compatibility, or dynamic allocation under Native
Strict. The actual Native ordinary executable gate exercises the
public resource source separately from Strict local slot proof; ordinary
success is not treated as Strict safety.

Direct unit tests/core_resource_owner.cpp exercises actual two-resource
allocation/release counts, null and intentionally rolled-back throw,
origin-preserving move and self-move, destructor and repeated reset,
single-cell physical address reacquisition and explicit heap provider.
The independent tests/s30_core_resource_cli.py compiles the public
Native Strict slot with actual union proof, links/runs it, requires
source-located actual inactive/unknown and heap rejection without
object, and separately compiles/links/executes an actual ordinary
Native resource workload with exact allocation/release/rollback and
two real resource instances checked by the program. The unit has
actual counters and the ordinary Native executable returns 42 only
after all state/count checks. No mocks, no host fallback for the
Native gate. Actual outcome awaits common S30 product build.

Primary references:
* https://eel.is/c++draft/basic.life
* https://eel.is/c++draft/class.union
* https://eel.is/c++draft/expr.new
* https://eel.is/c++draft/allocator.traits.members
* https://eel.is/c++draft/mem.res
