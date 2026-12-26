# S31 Native concrete bounded scalar matrix

The current owning public Native matrix is cx::ScalarMatrix from
support/cx/core/scalar_matrix.hpp. Its physical storage type is the same
public cx::ScalarMatrixStorage = int[16] in scalar_matrix_storage.hpp.
It has no allocator, host-library dependency, view or borrowed reference
escape. It is a concrete i32 row-major matrix, not a generic tensor,
dynamic container or new borrowed-stride BoundedMatrixView. The older
generic std::span-based view remains out of this Native scope.

A default matrix has rows=columns=size=0 and physical capacity sixteen.
reset accepts nonempty dimensions 1..4 inclusive, checks them with the
actual S30 scalar range primitive before any shape product, and fills
the active cells; on refusal neither shape nor old values change.
set/get validate both coordinates before calculating offset
row*columns+column. Private shape invariants prove this unsigned offset
is at most 15; the explicit physical-index check also refuses any
invalid offset. Invalid reads leave the caller-owned output unchanged.
There is no exposed mutable pointer, unchecked access or implicit
mixed/narrowed coordinate/value argument. This concrete object does
not expose copying/moving; ownership remains local. No dynamic
allocation, shared buffer, strided borrowed view or iterator contract
is claimed.

transpose performs a real row-major permutation into local fixed scratch,
commits every active cell exactly once and swaps dimensions after the
copy. It returns the measured count of committed cell writes, not an
estimate of machine instructions or total scratch stores. Empty
transpose returns zero; rectangular, square and single-cell layouts all
use the same checked private 4x4 bounds. Reset and transpose do not
expose inactive cells, and each reset initializes all newly active cells.
The actual ordinary Native runtime uses the complete checked wrapper,
whereas the Strict witness uses the very same public storage type with
literal in-bounds initialized elements only. Full dynamic indexing,
nested array-member or borrowed-view Strict proof is not asserted.
Real producer facts and exact physical access rejection must be
observed before marking the latter scope accepted.

The independent matrix model enumerates all sixteen nonempty shapes,
checks actual row-major coordinates, every value, invalid access,
transpose and round-trip, plus a fixed boundary/rollback unit. Real
Native compilation, actual direct internal link and executable success
are verified with actual dependency/physical facts, strict safety and
observed process actions. The primary C++ draft [array rules](https://eel.is/c++draft/dcl.array),
[subscript rules](https://eel.is/c++draft/expr.sub) and
[row-major mapping](https://eel.is/c++draft/mdspan.layout.right.overview)
motivate the concrete bounds and layout. This is not a claim of the
full standard mdspan API. Actual work counts and elapsed times will be
recorded after genuine execution.

