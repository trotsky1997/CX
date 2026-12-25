# 18A S02-r2: Buffer allocator-value and scoped owning views

S02 r2 reopens concrete containers for actual safety / observable resource
performance / Strict acceptance. S02 v1 remains historical normal execution.
This revision deliberately replaces Buffer::resource() with the single standard
allocator-value API: get_allocator() const&, uses_resource(memory_resource&),
allocator_type = std::pmr::polymorphic_allocator<std::byte>, and construction,
copy, resize initialization and clone with an allocator value or explicit
non-null resource reference. No parallel compatibility accessor. A value
identifies a borrowed resource; that resource must outlive allocations and the
owner. Default allocator identity is new_delete_resource, not implicit fallback.
Standard allocator construction accepts its valid resource pointer; dereferencing
an arbitrary returned pointer in user code remains explicitly forbidden under
Strict. Historical narrow API migration affects existing S01 / S02 consumers only;
ByteWriter, byte/text/CSV/record and other S03 contracts are not imported.

Borrow contracts: byte spans and checked element / span references require
a live lvalue owner; clear / resize / move / destruction invalidate affected
borrows (reallocation invalidates all); independent copy_slice owns its result.
Negative counts and out-of-range extents reject before allocating. Explicit
clone / unequal-resource move and allocation failure use the actual resource;
no fallback or hidden allocations. Resource trace measures actual selected
resource allocation/deallocation counts and failed clone, not a synthetic
wall-clock baseline. Independent owning/borrow executable checks lifetime and
normal rejected bounds; null upstream genuinely rejects reserve. Strict gate
compiles positive executables with policy mode 1, checks actual reports
(0 errors, 0 unsafe), and runs them. Negative tests never execute; actual caller
source must have the expected diagnostic, rather than an unrelated header
error. Includes local span / expected span escape, unchecked result, stale
borrow, temporary and explicit forbidden raw dereference.

Official references:
- https://timsong-cpp.github.io/cppwp/mem.poly.allocator.class
- https://timsong-cpp.github.io/cppwp/vector.capacity
- https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Modules.html

Acceptance pending actual matching frontend and exact S02-r2 source batch.

Actual direct-construction ordinary acceptance from this S02-only tree:
six programs under GNU C++23 and again under actual Hosted CXC29 (12/12):
core_buffer, core_buffer_resource_trace, core_buffer_collection,
core_container_pipeline_trace, core_allocator_strict, and owned.cpp. Both resource
traces observed origin_alloc=2, target_alloc=2, rejected=1,
live_after_destroy=0. Both pipeline programs reported physical matrix index 11
with value 42, wrap=1, owned ranges=2, retained value=15, invalid_ranges=3.
No timing baseline or overall speed claim. Strict currently detects a
temporary-loan provenance issue in the delegated and direct PMR default
constructor. This is *not* Strict acceptance; matching actual checker cases and
the dead-resource/explicit raw-deref negative controls remain necessary.

C++ working draft [mem.res.global] describes the process-static resource
from new_delete_resource; in contrast get_default_resource may have any resource
lifetime. [mem.poly.allocator.ctor] states that copying a polymorphic allocator
preserves its resource identity; [vector.cons] defines construction with the
specified allocator. The small standard allocator value itself is not the
lifetime-bearing resource and must not be confused with it. Sources:
- https://timsong-cpp.github.io/cppwp/mem.res.global
- https://timsong-cpp.github.io/cppwp/mem.poly.allocator.class
- https://timsong-cpp.github.io/cppwp/vector.cons

S02-r2 also owns precisely the two necessary CXC Strict provenance contracts:
owned expected alternative and PMR allocator value/resource lifetime. S03
and S14 do not duplicate them. Matching actual PMR minimal cases show the
allocator value returned via static resource passes, static-resource vector
construction FalsePositive CX2004, and a returned vector backed by a local
monotonic resource incorrectly accepts. The last is a genuine safety
missing rejection, not a reason to change spelling to silence diagnostics.
The revised concrete Buffer gate also requires compile-only rejection of
explicit and factory construction escaping a local resource (never execute).

The actual matching PMR revision exposed a real consumed-object access in the
original Buffer move constructor and assignment: clearing storage after
transferring it is forbidden by Strict. We now use the defaulted vector
move constructor and reconstruct the destination member using its noexcept
move constructor for unequal allocator identity. No cleanup of a consumed
source, no promise that a moved-from source is empty, and no destination
allocation on transfer. Only destruction or reassignment of the consumed
source is permitted by the public contract in Strict. The normal tests no
longer access it and do not conditionally skip the move paths. The resource
trace still checks exact transferred pointer identity, selected resource,
no allocations, and all deallocations; the Strict owned positive exercises
both move construction and assignment. New matching actual results pending.

Expected negative uses genuinely unchecked operator* on an expected containing
a reference; std::expected::value() is a checked throwing operation (not this
safety obligation). The new matching compiler initially accepted that checked
operation correctly. The separate stale-span negative after clear remains a
real missing rejection and is not executed. The named-span diagnostic experiment returned the same CX2004, so generic
range production is unchanged; the provenance rule must distinguish a view
from its backing owner and reject local escape.

Actual post-consume removal reran three affected ordinary programs on GNU23
and Hosted29: 6/6. The subsequent explicit safe reassignment additions to the
unit and ownership positive also passed on both engines: 4/4. Resource counting
remains origin2/target2/reject1/live0. The earlier six actual matching Buffer
negative controls did pass (4 escapes including both local resource returns,
raw deref, deleted temporary); positives and stale view rejection remain
blocked by genuine resource-versus-owned-data provenance. These results
are Hosted evidence only. Native public consumer has its own real entry
and is not yet passing.
