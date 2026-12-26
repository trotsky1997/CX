# 18A S31 independent bounded concrete Core container trace

Scope: actual public fixed scalar collection, matrix and buffer storage
aliases and ordinary concrete scalar wrappers. Strict admission is
limited to the directly represented fixed local scalar array, with
complete explicit braced initialization and constant literal indexing.
No broad proof of dynamic bounds, wrapper calls, arbitrary borrowed
views, generic elements, heap lifetime or exception transport is asserted.
No Hosted or host C++ standard library fallback.

The independent Strict fixture tests/fixtures/s31-bounded-container/strict_storage.cpp
uses the actual production ScalarCollectionStorage (three arrays of
16 cells), ScalarMatrixStorage (one array of 16 cells), and
ScalarBufferStorage (two arrays of four cells), for 72 distinct real
scalar regions. Each explicitly initialized element is read, written and
read at a literal in-bounds index; the actual Native Strict policy and
producer counters are observed, real object internally linked and run
42. The negative fixtures cover definite literal out-of-range, unknown
dynamic index, partial initializer (outside current proof subset), and
array-local escaping reference; precise actual proof diagnostics reject
without publishing an executable object and are never executed. The
72 cells are actual public storage identities/regions, not simulated
capacity.

The separate ordinary native integrated consumer exercises the real
ScalarStaticVec and ScalarRing with selected logical capacities,
zero/full/negative/excess/invalid-bound controls, LIFO and FIFO order
including wrap-around. Actual runtime predicates check 256 vector
pushes and pops, 192 ring pushes and pops in wrap workloads (plus
capacity-one control), 384 actual reported transpose moves in a 3x4
matrix with observed row-major mapping and inverse mapping, and
unchanged invalid matrix output and invalid/overflow dimension request
before any unsafe indexing. No exposed raw view is assumed; the
concrete ordinary matrix has checked get/set only.

The real bounded Buffer uses actual S30 ResourceOwner and HeapResource
hooks via two resource ledgers, not fake storage or allocation telemetry.
It checks invalid initial operations before allocation, one null
refusal and one deliberate throwing acquire without mutating the empty
owner, and 32 cycles of eight appends/reads with retained storage
(256 actual checked writes/reads), full and invalid rejection, clear
and resize, resource identity transfer, move without extra acquire,
exact successful allocation/release balance and no live resource after
reset/scope. Payloads are scalar, so this is not a nontrivial generic
destructor-count proof. No arbitrary borrowed pointer or future byte/text
stream API is tested.

The independent runner tests/cx_s31_native_bounded_container_trace_cli.py
uses current actual installed CXC and public support header path, true
Strict .o witness and ordinary Course .obj exception-resource witness.
It measures actual physical compiler counters arrayAliasChecks,
arrayLayoutChecks, arrayLifetimeChecks, arrayBoundsChecks,
arrayReadChecks, arrayWriteChecks, arrayPhysicalRegions, real LowIR,
machine/object/link proof and execution; per-PID strace actual file
and process events and monotonic elapsed. The runner executes only
accepted products and must see no foreign compiler/SDK/host header
fallback or IP connection. The ordinary operation/resource counts are
actual program predicates before return42, not an allocation census or
invented timing baseline.

Primary references: ISO C++ working draft fixed array declaration and
subscript semantics (https://eel.is/c++draft/dcl.array),
object lifetime rules (https://eel.is/c++draft/basic.life), and
row-major multidimensional mapping
(https://eel.is/c++draft/mdspan.layout.right.obs). This concrete
product-specific subset does not claim general mdspan/container or
Strict lifetime coverage.

