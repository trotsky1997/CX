# 18A S30 independent Core scalar union and resource ownership trace

Scope: actual public Native Core fixed-width scalar result storage and
explicit resource owner. Strict admission is only the directly represented
local scalar union active lifetime, using the real public
cx::ScalarResultStorage type. Ordinary Native separately exercises the
real concrete ScalarResult and nontrivial resource owner. This is not a
claim that arbitrary tagged classes, generic std::expected, heap allocation,
exceptions, resource lifetimes or all C++ union forms are proved by Strict.
No host C++ standard-library fallback is allowed.

The independent public consumer fixture is
tests/fixtures/s30-core-resource/strict_union.cpp. It creates 32 distinct
actual designated local scalar union regions. Each is read only with its
current member, directly changes from value to error and back to value
through two branches assigning the same member, and then reads the selected
member. The genuine typed Native Strict proof and real physical output are
observed, then the separate actual internal link and execution return 42.
The definite inactive read and differing-branch merge fixtures must refuse
with actual CXN1004 (definite, unsupported:false) and CXN0001 (unproved,
unsupported:true), respectively, at their actual line, without a usable
object or execution. No arbitrary union alias, nesting, nontrivial
member or escaped lifetime is admitted.

The separate ordinary Native resource fixture owns a real noncopyable
Payload containing the production ScalarResult. It performs 32 actual
replacement rounds and active scalar result transitions via the production
ResourceOwner with two distinct ledger resources wrapping the real
HeapResource new/delete hooks. Exact successful construction and destruction,
live payloads, resource acquire/release, null refusal and throwing
construction rollback are actual executable predicates. After a null
or throwing acquire the prior owner/payload is unchanged. Moving across the
two resources releases the destination's old object, transfers the
original pointer and resource association, and performs zero new resource
acquires. Scope exit balances the 34 successful constructions/destructions,
33 origin and one destination successful acquires/releases, and zero live
payloads. Expected constructor attempts 35 (one throws), one explicit
null denial, origin 35 attempts/33 successes and destination one success.
The checked wrong ScalarResult accessor throws its real tag and the
active error remains unchanged. A separate caller-owned ScalarSlotResource
exercises one actual successful placement and a refused occupied replacement,
then reset without fallback. These counts are checked by real compiled
program exit42; they count actual resource hook and user object lifetime
events, not a claimed census of all runtime malloc/exception transport.

tests/cx_s30_native_core_resource_trace_cli.py builds only this independent
actual public fixture set after dependencies are ready, with current Native
SDK and explicit support headers, real object/link proof, per-PID process
audit and real monotonic duration. It forbids unrelated foreign compiler or
host standard include fallback and does not execute negative inputs.
The proof fields unionLayoutChecks/unionLifetimeChecks/unionReadChecks/
unionWriteChecks/unionMergeChecks/unionPhysicalRegions are actual
compiler observations; syscall observations are separate from the user
lifetime predicates. No timing baseline, speculative optimization, hashes
or generalized implementation claims.

Primary references: ISO C++ working draft object lifetime and union active
member rules (https://eel.is/c++draft/basic.life,
https://eel.is/c++draft/class.union), expected alternative rollback ideas
(https://eel.is/c++draft/expected.object.assign) and exact resource
allocation/deallocation contracts (https://eel.is/c++draft/mem.res.class).
The present product-specific fixed scalar contracts do not claim full
standard-library expected or memory_resource conformance.


## Actual final dedicated developer-container gate

All eight exact independent invocations passed with actual per-PID process
audit in the dedicated cx-m2-dev container, outer monotonic 1,422,563,440 ns.
The ordinary fixture is compiled to the genuine Course .obj format for
Native exception support; the Strict fixture and two rejected inputs
remain .o. The same actual installed CXC is used throughout. No Cloud
direct-only result or fabricated trace is used.

The real Strict policy reports coreUnionScope native-core-active-union-v1,
Native backend / CXCfronted, mode 1, fullStrict false. Actual two initialized
functions, 32 union physical regions, one union layout check, 32 lifetime
checks, 128 reads, 96 writes, 2,640 merge checks. Common object proof
observed 32 regions, 128 field reads and 128 field writes (including
initial stores), two initialization partitions. Actual CFG 1,606 nodes/
1,700 edges, 546 blocks/1,604 instructions, 3,223 node-work steps,
3,472 edge-work steps, 11,208 scheduler node steps and 5,044 scheduler
edge steps. Actual initialized functions2/2, errors0, unsafe0 and
validated LowIR/ABI/Machine/Object true. Real object 9,464 bytes,
internal link 2 objects/11 relocations, executable 8,192 bytes, actual
target42. Observed compile/link/run elapsed 253,608,341 / 169,738,905 /
9,341,697 ns.

Both negative inputs were actual CXC refusals, return1, no object and not
executed. The definite read of an inactive alternative is actual CXN1004
at strict_inactive.cpp:6:12 unsupported:false. The differing branch
case is actual CXN0001 at strict_divergent.cpp:6:12 unsupported:true,
"union member active lifetime is not proved on all checked paths".
Actual respective invocations 179,297,320 / 149,354,035 ns. The prior
valid object bytes remained intact.

The separate actual ordinary Course resource and ScalarResult executable
produced a 22,088-byte object, internal link three objects and 333
relocations, 16,384-byte executable, actual result42. The executable
returns 42 only after all explicit lifetime/resource assertions: 32
actual owner replacements with real nontrivial Payload, 35 constructor
attempts including one throwing, 34 completed constructions and
destructions, 33 origin and one destination successful resource
acquisitions/releases, zero live payloads; one null-denied attempt, one
constructor throw, checked ScalarResult accessor throw, prior owner
unchanged on each failure, exact origin transfer and no further resource
acquires on move, caller-owned singleton slot occupied replacement
refused and reset. These are actual program predicates, not a new
Strict proof or a census of exception runtime allocations. Actual
ordinary compile/link/run elapsed 122,661,086 / 188,993,342 /
12,305,977 ns.

Aggregate audit observed only the four actual CXC compile invocations
(two accepted, two rejected), two CXC internal links and two valid
target executions. Actual trace bytes 455,490, openat 270, read 191,
newfstatat 512, readlink 441, mmap 148, munmap 5, brk 44,
getdents64/statx/connect 0. The ordinary target observed one mmap;
Strict target observed zero mmap. Those process-level syscalls are not
equated with the explicit resource hook allocation/release counters.
No foreign compiler, host C++ standard-library fallback or IP
connection was observed. The actual receipts are the measured scope,
not a benchmark/general safe heap proof.

