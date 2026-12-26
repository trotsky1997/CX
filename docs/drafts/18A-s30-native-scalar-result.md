# S30 Native concrete scalar result and active member

The selected current native public headers are
`cx/core/scalar_result_storage.hpp` and
`cx/core/scalar_result.hpp`. The first provides the actual public
two-member scalar union used by the second's inline tagged
`cx::ScalarResult`. `ScalarError` and `ScalarUnexpected` are owning
concrete values; they borrow no input strings, own no allocations,
and require no standard library headers. One member is initialized
at a time. Copy/move of these trivial alternatives preserves the active
member; replacing one first assigns the new member, then publishes the
tag. Checked value/error access returns by value or throws the
concrete `BadScalarResultAccess` record without altering state.
Successful construction, observation and replacement allocate no
storage beyond the result object; the exception runtime is not
claimed allocation-free. No rollback of a throwing element
constructor is claimed because scalar alternatives do not have one.

The current Native Strict proof boundary is direct local typed
`ScalarResultStorage` initialization, field write/read and
conservative control-flow merge, using the same production header
rather than a duplicate fixture declaration. The ordinary Native
tagged wrapper's methods, copying and checked exception paths are
separate actual executable evidence, not general Strict class,
template, arbitrary union, or exception proof. Historical generic
`cx::Result<T,E>` based on a host standard library and later Core
headers are not the admitted current Native SDK surface; no fake
standard headers or fallback are introduced, no current claim of
full generic expected or concrete containers. Future stages must
migrate their actual dependencies.

Lifetime rules: WG21 working draft
https://eel.is/c++draft/class.union.general and
https://eel.is/c++draft/basic.life describe the active union member
and assignment's lifetime effects. https://eel.is/c++draft/class.copy.assign
and https://eel.is/c++draft/expected.object.assign inform the concrete
trivial copy and replacement design; the broader generic expected's
throwing-construction rollback is explicitly outside this scope.

Tests use a genuine installed CXC Native frontend/internal linker;
direct Strict positive reads both alternatives on real separate calls
and returns 42. Negative fixtures read the inactive member, read a
previous member after a switch, or read an uncertain member after a
conditional merge. They must fail closed before new output or stale
execution. Ordinary checked-access and copy/move transition unit
returns 42. ## Actual final Native acceptance

Shared final installed CXC, actual wslc full strace audit, rc0.
Inner 1.2229186110002956 s and outer 1.301241018 s (instrumented
workflow, not a comparison). The pure observer unit passed 2/2.
The Direct Strict production storage positive, and each restored
positive, proved one layout, one lifetime, two reads, one write,
one merge and one physical region; functions2, unsafe0/errors0,
validatedLowIR true, CFG nodes27, machine functions2/instructions21,
actual ET_REL2888 B. Actual Native internal link emitted ET_EXEC4096 B,
entry4194640, objects2/relocations12, EH0/RTTI0; actual exit42.

Same-path inactive observation at main.cpp:4:12 and post-switch
inactive observation at 5:12 both refused CXN1004, unsupported false,
"read of an inactive union alternative". Conditional uncertain
merge at 5:12 refused CXN0001, unsupported true, "union member active
lifetime is not proved on all checked paths". The actual rejected
union work had layout1/lifetime1/read0/regions0 for all three,
writes0/1/1 and merges0/0/1 respectively. All three had no new object,
no link/target execution, unchanged prior object and executable;
each restored original actually compiled, linked, returned42.

Ordinary Native checked result unit deliberately used genuine Course
.obj output, not Strict .o or a Hosted fallback: actual object7584 B,
ET_EXEC12288 B/entry4196272, objects3/relocations204, runtime member
requests17/hits10/built7/EH2/RTTI1. Value-to-error and error-to-value
transitions, trivial copy/move, both typed BadScalarResultAccess
throws/catches and unchanged alternative after misuse ran to exit42.
No arbitrary nontrivial constructor rollback or allocation-free EH
claim. Total observed strace work: eight genuine compile invocations
(five accepted, three rejected), five actual internal links and five
actual executable invocations all42, no external source compiler or
linker. Evidence is the observed final run, not the predicted test
work.

Reproduce the observer unit and actual independent run:

    python3 tests/s30_native_scalar_result_observe_unit.py
    python3 tests/s30_native_scalar_result_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
