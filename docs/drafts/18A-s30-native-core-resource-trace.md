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

