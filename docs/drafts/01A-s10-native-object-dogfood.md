# S10 default Native Strict scalar aggregate object dogfood (draft)

The independent two-source package enters through the real local CX default
build/run path with no alternative compiler or third-party SDK or standard
library. Each source declares its own trivial scalar-field aggregate and two
distinct stack owners, fully initializes both fields in both objects, checks
the concrete initial values, writes just the first object's value and the
second object's tag, and checks the unchanged neighboring fields and other
owner before returning the actual updated field. Main returns 42 only if
those observed mutations and distinct field values are correct. The
auxiliary TU is another separately compiled object witness, not a claimed
cross-TU call. Two independently produced real ELF objects are passed to
CXC's actual internal Native linker, then the real application runs.

The current Strict acceptance envelope is the fixed scalar-field, trivial,
non-union aggregate object subset. The per-TU actual C++26 mode is checked
against every real compiler invocation's single `-std=c++26` option and
published safety report, sole `native-object-scope-v1`, mode 1, accepted
proof, zero unsafe/errors, previous mandatory type, source/runtime,
constant-only and validated LowIR/CFG facts. The current selected class
layout, object lifetime and member access proof counters must record
positive real work, including actual projected objectMemoryRegions,
objectFieldReads and objectFieldWrites. The objectCallChecks counter is preserved, not
artificially forced positive if no hidden-this calls are admitted.

Four same-path negative cases require actual source-bound safety refusal:
a missing field initialization despite a write to a different field, a local
aggregate member escaping by reference, a whole-object copy not yet admitted
by this Strict scope, and a user-defined constructor/class path not yet
admitted by that scope. No negative program is executed. Each rejection
must leave no rejected object or accepted sidecar, no link and no stale
program invocation. Restore the same source after each and actually
rebuild, link and run with exit 42.

Ordinary Native class layout/constructor/destructor/value, inheritance,
slicing, virtual dispatch and RTTI semantics are covered by separate
producer-level native tests as available; no such additional Strict proof
is manufactured by this scalar aggregate dogfood. In particular, it does
not claim general object lifetime closure, virtual target proof or destructor
side effects as already verified Strict. The S01 historical unsupported
aggregate decline changes to an overlapping union lifetime decline,
because an admitted scalar aggregate must now compile, not be rejected to
preserve an obsolete test. Earlier valid inputs and other negative
contracts are unchanged.

Observed real Native compile, internal-link and app invocation counts are
recorded from the same actual process traces, and all emitted proof, CFG
work and scheduling facts from actual published sidecars. Monotonic elapsed
seconds cover valid runs, actual refusals and restorations including
instrumentation; not an isolated benchmark or claimed optimization. Pure
gate tests are not actual compiler evidence.

Reproduce:
    python3 tests/s10_native_object_unit.py
    python3 tests/s10_native_object_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending; old profiles are rejected and no fallback.
Current safety scope remains partial (`fullStrict=false`).

Primary C++ working-draft references for distinct object lifetimes,
initialization, and virtual-dispatch boundaries:
- https://eel.is/c%2B%2Bdraft/basic.life
- https://eel.is/c%2B%2Bdraft/class.base.init
- https://eel.is/c%2B%2Bdraft/class.virtual
