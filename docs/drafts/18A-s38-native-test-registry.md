# S38 Native bounded test registry and assertions

The concrete public cx/test/native_test.hpp introduces an explicit
ordinary Native fixture registry. It is not the historical generic
hosted test framework, dynamic test discovery, a shell executor or a
Strict proof for arbitrary callback bodies. The registry owns at
most eight named task-authored function entries (explicit reducible
capacity before registration), records positive unique IDs and
case-sensitive unique ASCII names of 1–32 bytes, and executes in
insertion order. Name bytes are copied into owned storage; caller
changes cannot rewrite a registered case. Invalid IDs/names/null
callbacks, duplicate IDs/names, capacity, reentrancy and rerun are
reported explicitly; no new case is partially published on failure.
The callback is the actual typed in-process fixture function,
not a guessed status or external process. There is no command
lookup, network operation or ambient registration.

A fresh NativeTestCase owns the actual four-cell scalar backing
NativeTestResultStorage and first bounded diagnostic. Each admitted
assertion increments the real assertion count once; a failed
admitted assertion also increments failures. Up to 64 assertions
are admitted per case. The first refusal after that count records
an assertion-limit failure, and later refused assertions are not
invented admitted failures. An empty/no-assertion case fails,
and an empty registry is not a passing suite. Registration order,
case outcomes and aggregate counts are actual observed callback
behavior. A completed run returns normal registry completion
separately from all_passed(), so real failed cases cannot be
mistaken for a passing run.

The initial failed assertion's diagnostic is a checked owned
UTF-8 ByteBuffer up to 64 bytes (including valid escaped zero
or control scalars), with no silent truncation. An invalid
first failure diagnostic is explicitly flagged invalid and
publishes no message bytes; later failing diagnostics are not
read or substituted. Passing diagnostics are not inspected.
Results own their exact registered IDs/names, state, admitted
checks/failures and limitation/diagnostic facts. The registry
publishes result snapshots only after completion. This is
isolation of each new owned assertion state, not a memory
sandbox for arbitrary user code, process isolation or a
preemptive deadline on a fixture. User-authored fixture
exceptions/unknown external effects are not certified; the
current ordinary callback ABI is explicit.

The actual focused Native fixture verifies duplicate and
invalid registration, logical capacity, owned stable names,
non-sorted insertion order, a genuinely called shared callback
used by two independent cases, an actual first bounded binary
diagnostic, ignored later malformed diagnostic, explicit invalid
first diagnostic, assertion-limit behavior, no-assertion case,
protected reentrant registry operations, after-run invalid
access/rerun, empty suite and independent passing suite.
The exact tested main fixture executes seven callbacks with
actual caps and aggregate assertions checked by distinct target
failure codes; an additional independent passing suite runs its
own eighth callback. The instrumented runner compiles one
actual Native ordinary TU via the real selected compiler, links
via CXC's internal linker and executes the actual task binary
without invoking another process or shell. Actual dependency and
physical object/image/link receipts and runtime counter assertions
are saved; no fabricated report is emitted from the target.
The separate report layer consumes the completed real registry
and summary, not an alternative mock case model. The separate
direct fixed-array Strict storage witness uses the same
actual backing alias without claiming indirect fixture proof.
