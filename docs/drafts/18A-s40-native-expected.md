# S40 — finite selected Native expected dependency

The actual CX runtime frontier after array selection is
`support/cx/core/result.hpp:6:2 <expected>`. The required
`cxrt.hpp::DispatchResult` is `cx::Result<std::uint64_t, DispatchError>`:
the genuine runtime returns a count or `std::unexpected(DispatchError)`,
uses the discriminator, dereferences the success and inspects the error.
The unchanged enum and error aggregate definitions have moved to
`src/runtime/dispatch_error.hpp`, used by the actual runtime and this
independent consumer. The fixture exercises that real type and the same
return idiom, not the full dispatch implementation or worker execution.

The finite newly owned source header `cx/native_expected.hpp` and actual
selected `<expected>` wrapper implement only bounded cv-unqualified
trivially copyable alternatives with nonthrowing copy operations. Storage
is a tagged union with an explicitly constructed value or error; the
language's trivial union copy operations transfer the active alternative
and start its lifetime. Void has a real success-empty alternative and
owns an error only in the error state. No dynamic allocation or inactive
error construction is required. Strong transition guarantee is limited to
the admitted nonthrowing copy operations; arbitrary nontrivial owners and
throwing copies are excluded, rather than claiming general rollback.
The actual `std::unexpected` deduction/return path, discriminator,
unchecked observers, and explicit copy/transitions are in the finite
scope. Incorrect-state dereference/error access is a checked precondition;
`value()` is deliberately absent until genuinely typed
`bad_expected_access<E>` can be supported. No broad feature-test macro,
monads, arbitrary conversions or complete standard conformance claimed.

The direct gate uses the exact source-owned wrapper and header,
not an allegedly installed new expected component. It uses the currently
installed real freestanding runtime, records actual dependencies including
the production DispatchError identity, internal Native link proof, and
real target exit42 after 16 rounds of value/error/void transitions and
48 boundary result cases. A rejected nontrivial type, absent throwing
`value()` API and unsupported Strict compile may never replace the prior
accepted ordinary object/dependencies. No target is executed on failure.
Actual precise observations and timing pending the one coordinated gate.
S40 remains blocked; span/string_view and the full CX/CXC source are not
silently admitted.

## Actual first run and exact observer completion

The current genuine CXC from the installed limits/array/counter runtime
compiled, internally linked and executed the exact source-owned expected
wrapper/header with the actual CX production DispatchError source identity.
All 16 rounds and 48 authored result cases passed, with 32 live value/error
state changes and 48 void success/error state changes; independent copied
error values, self-assignment, equal alternative types and the aggregate
arrow accessor were actually checked. No mmap or brk was observed in the
target trace. The dependency record accepted 20,001 input bytes,
nine identities and 25 probes, with the two exact source expected files
and shared DispatchError identity.

| Actual action | Result | Elapsed |
|---|---|---:|
| Ordinary Native compile | rc0, ELF 18,416 B | 1.092158588 s |
| Internal Native link | rc0, ELF 8,192 B, 2 objects/76 relocations | 2.967757045 s |
| Native executable | rc42, no allocation system calls | 0.010374040 s |
| Nontrivial alternative | rc1, actual native_expected.hpp:21:5 static assertion failed | 0.941597342 s |
| Absent throwing value accessor | rc1, unchecked_value.cpp:4:18 no member of that name | 0.963577966 s |
| Unsupported Strict source | rc1, actual CXN0001 unsupported | 1.813107148 s |

The first observer ended at 5.295813857 s after the real nontrivial
negative had already refused and actual prior object/dependency bytes
had been compared unchanged. It expected the static_assert custom
message, but the actual diagnostic only gave its precise site and
reason. Site 21:5 is the actual `__is_trivially_copyable(T)` assertion.
That observer was corrected without any product change. The exact
replay of all four completed actions used the saved original per-PID
traces/dependency/link receipts, and executed only the two missing
negative compiles. The completed observer passed rc0 at **3.075544864 s**
with four replayed actions and two new actual calls. The prior temporary
object was gone, so each of the two fresh negative cases proved no
object/dependency publication (not a comparison against unavailable
old bytes). The exact Strict first diagnostic was
type_traits_core.hpp:8:19 CXN0001 unsupported:
template parameter outside native basic type substitution.

Six distinct actual executions (4 compiler invocations, one internal
link, one Native target), 3,045,234 trace bytes, no foreign executable
or external IP connection. Raw original
`/evidence/S40/receipts/native-expected-direct/` and
`/evidence/S40/native-expected-direct.{log,time}`; exact completion
`/evidence/S40/receipts/native-expected-direct-completion/` and
`/evidence/S40/native-expected-direct-completion.{log,time}`.
This is the direct verified source-only expected scope. Actual selected
installation and the original cxrt source retry are separate gates;
no complete Native Strict bootstrap or general expected conformance claim.

## Selected install gate (before actual execution)

The same runner now has an explicit `--installed` positive-only mode:
it requires the two actual files selected from the installed SDK
freestanding headers component, includes only the CX runtime directory
for the shared production DispatchError identity, and never supplies the
CXC source wrapper or runtime include directories. The recorded direct
negative controls above are not repeated merely for packaging. This gate
will make three actual calls (compile, internal link, Native target)
against the freshly selected matching installation before the original
cxrt frontier retry. No additional producer build is authorized here.

### Actual selected installation result

The installed positive-only gate passed first attempt **3/3**,
**3.676552780 s** total: compile 0.802238485 s, internal link
2.671943033 s, actual target rc42 0.009236724 s. Selected dependency facts
show exactly the installed
`installed-g1-closure-runtime/sysroot/usr/lib/cxc/freestanding-headers/include/expected`
and `cx/native_expected.hpp` plus the genuine CX DispatchError identity,
20,001 input bytes, nine identities and 33 probes. The actual ELF object
18,416 B, executable 8,192 B, two objects and 76 relocations, 48 result
checks, 32 value and 48 void state changes, zero allocation syscalls.
Three real calls, 1,607,098 trace bytes, no foreign executable or external
IP connect. No direct negative repeated, no source wrapper overlay.
Raw `/evidence/S40/receipts/native-expected-installed/` and
`/evidence/S40/native-expected-installed.{log,time}`.

The subsequently attempted original cxrt source reached its next genuine
preprocessor blocker `support/cx/core/result.hpp:7:2 <span>`
(actual compile 0.768936282 s, outer 0.880400783 s, no object). This closes
the selected expected prerequisite only; G1 full source remains blocked,
no self-bootstrap generation is established.
