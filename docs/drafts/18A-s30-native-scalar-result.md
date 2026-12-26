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
returns 42. Actual shared product results and traces pending.

Reproduce the observer unit and actual independent run:

    python3 tests/s30_native_scalar_result_observe_unit.py
    python3 tests/s30_native_scalar_result_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
