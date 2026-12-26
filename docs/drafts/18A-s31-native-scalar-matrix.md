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

## Actual S31 matrix acceptance

The actual first full matrix gate passed (exit 0, elapsed 1.563353429 s)
on the same final Native CXC kit. Direct ordinary Native compile,
internal link and execution returned 0/0/42 respectively, with observed
action elapsed 243809368 / 155185715 / 23333262 ns (including tracing).
The emitted object was 68480 bytes, the validated image 49152 bytes.
The actual executable passed all sixteen fixed boundary checks and all
sixteen nonempty 1..4 by 1..4 matrix shapes. The generated workload
verified 16 resets, 16 shape/capacity observations, 100 initialized
reads, 100 sets, 100 post-set reads, 16 invalid reads and 16 invalid
writes, 32 real transpositions, 200 returned committed transpose
writes, 100 transposed reads and 100 round-trip reads. These counts
are checked operations of the actual runtime program, not guessed
machine instruction or physical memory transaction totals.

The same public fixed-storage Strict program compiled, internally
linked and returned 42, actual action elapsed 249268943 / 190258154 /
21770114 ns. Actual policy native-core-fixed-array-v1 and the scoped
CXCfronted Native safety report passed with fullStrict false. It checked
one actual function, one alias/layout/lifetime check each, five array
bounds checks, three reads, two writes and sixteen physical regions.
Actual object memory facts had sixteen regions, three field reads
and eighteen field writes (including initialization), CFG 62 nodes /
61 edges / 95 work steps. LowerIR, machine, object and ABI validation
were true with zero errors and zero unsafe operations. The actual
Strict object was 2264 bytes, internal linked image 4096 bytes. This
is direct fixed constant-index storage evidence, not a claim that the
ordinary dynamic matrix wrapper or general array borrow is Strict.

Four real rejection actions produced no object: literal index
out-of-bounds CX3001 at 2:83, unsupported false; unknown dynamic
index CX3003 at 2:97, unsupported true; uninitialized storage
CXN0001 at 2:12, 2:42 and 2:61, unsupported true; and the actual
mixed-dimension deleted-overload refusal. Their observed elapsed
times were 145176699 / 144198961 / 148998058 / 126132706 ns.
All ten actual traced actions each contained one exec of the expected
compiler or program; no external frontend or target execution on any
negative. The genuine first pass is recorded directly; no additional
build, rerun or synthetic baseline was performed.
