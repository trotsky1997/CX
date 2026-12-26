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

## Actual S31 acceptance receipt (dedicated Linux x86-64)

The exact final shared installed Native CXC and this exact frozen runner
passed all ten actual invocations on the first attempt, exit 0, measured
outer elapsed 3.802405690 s. Raw evidence:
`/evidence/S31/receipts/independent.log`, `independent.time`, and
`independent/` (per-invocation actual stdout, stderr, PID traces and
event records). No additional benchmark or repeated run.

The admitted Strict program reported three actual array alias checks, six
layout and six lifetime checks, 216 bounds checks, 144 reads, 72 explicit
writes and 72 physical checked scalar regions. Object-level reads/writes
were 144/144 (including initialization). The CFG had 2 initialization
partitions, 433 blocks, 1,375 instructions, 2,752 nodes/2,750 edges;
actual work was 5,006 node evaluations/5,004 edge reads, with 17,772
scheduler-node/7,754 scheduler-edge steps and 2,024 rounds. The report
had one checked function, zero errors/unsafe operations and true ABI,
LowIR, machine and object validation. Machine code counted 724
instructions/1,010 MIR instructions/4,081 code bytes, 288 branch and
12 machine relocation checks. Actual object 8,552 bytes, internal link
of two objects and ten relocations emitted an 8,192-byte executable,
which returned 42. Observed compile/link/target durations
408,928,406/393,450,541/15,169,640 ns.

The four compile-only refusals all actually returned 1, produced no
new usable object, and retained prior accepted object bytes. The exact
fixtures produced:

- strict_oob.cpp 5:12 CX3001 (unsupported=false), constant array index
  is outside checked extent.
- strict_dynamic.cpp 5:12 CX3003 (unsupported=true), array index lacks a
  proved constant bound.
- strict_partial.cpp 4:5 CXN0001 (unsupported=true), array initializer
  lacks exact typed element coverage; secondary access refusal at 5:12.
- strict_escape.cpp 5:12 CX2004 (unsupported=false), returning a reference
  to a local or temporary object; related unsupported result/arity and
  canonical result diagnostics at 3:1 and 7:21 were also retained.
  No rejected program was executed.

The separate ordinary Course object (34,624 bytes) linked three actual
objects and 388 relocations into a 20,480-byte executable and returned
42 only after all four real public container predicates passed. This
covers 256 StaticVec insertions/pops, 192 Ring insertions/pops with true
wrapped FIFO order, 384 returned Matrix transpose-cell moves and
256 bounded Buffer appends/reads, including the exact resource-ledger
acquire/release balance and failure rollback. These are checked runtime
source predicates, not global allocation counters or a claim that these
wrappers are Strict. Observed ordinary compile/link/target durations
498,058,974/504,170,041/18,245,959 ns.

Actual audit: six CXC compile processes (four failed), two internal
links, two accepted target executions; no foreign compiler or
AF_INET/AF_INET6 connection and no host-header fallback. Cumulative
raw traces 612,060 bytes; 368 openat, 288 read, 742 newfstatat, 645
readlink, 198 mmap, seven munmap and 60 brk calls; zero getdents64,
statx or connect. The admitted Strict target made no mmap calls and
ordinary target one mmap; this is not a malloc census.

