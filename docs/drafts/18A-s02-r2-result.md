# S02-r2 required S01 Core revision: one cx::Result

The actual Native compiler cannot expose the existing std::expected alias
because the actual standard-library concepts feature guard is not met. Do not
fake a language feature macro, define substitute declarations in std, or
provide a Native-only compatibility fork. The single public Result<T,E>
implementation uses an active union of T or E and a discriminator, and
Unexpected<E> explicitly selects the error alternative even when T and E are
the same type. Result<void,E> uses an empty success unit and owns E only on
failure. All Core callers use this same API. Existing future modules have only
mechanical shared Result API migration, not implementation of later scopes.

Value and error access cvref semantics follow ownership; wrong value() or error()
throws BadResultAccess; * and -> require presence. Strict must recognize the
genuine declaration and check the correct alternative, not pretend the old
std::expected-specific rule proves this type. Constructors form one alternative;
cross-alternative assignment prepares or saves the no-throw-movable
alternative before destroying the current one. If constructing after a
destruction throws, restore the previous active alternative before rethrow.
There is never an externally visible valueless state, and cases without a
safe restore are constrained out. Same-alternative assignment retains a
live alternative even on failure. No duplicate owned payload, heap allocation
in Result storage, or split ABI is introduced.

Actual standalone Native C++29 capability probes before selecting the
implementation: genuine std::variant trivial and move-only alternative
lifetime; templated tagged union, nontrivial move-only owner with true
placement construction and destruction ledger; actual constexpr
construct_at/destroy_at plus cross-alternative static_assert, and native
throw/catch of std::exception-derived class. All six compiled, linked and
ran successfully (rc0). These are capabilities, not yet proof of the actual
Core Result implementation. Production actual validation and independent
owner/lifetime trace must pass on Native; GNU/Hosted results are separate.

The first actual internal linker run of the new Result encountered external
std::exception destructor/vtable symbols solely because BadResultAccess
initially inherited that type. The public exception now has its own nonvirtual
value type (catch cx::BadResultAccess explicitly), preserving throw/catch
semantics without an unnecessary standard polymorphic ABI dependency.
This is a deliberate sole-API contract, not a Native-specific branch.

Actual new Core tests: Native internal Result model, value unit and independent
lifetime trace passed (checked wrong-alt catches, move-only active alternative,
void and T==E, throwing cross-alt rollback). Real Native internal StaticVec,
Ring and Matrix public programs passed. Existing ordinary GNU/Hosted concrete
collection/Result tests: 16/16 as their own evidence; GNU actual CoreBase seven
production objects and ten dependent error/Buffer users all passed. Native
CoreBase seven object compile and actual direct public provider user passed with
explicit system ABI link; pure internal full ABI link remains blocked. These
are separate gates.

Design reference (C++ working draft, not an implementation compatibility
claim): [class.union] defines one active member; [expected.object.assign]
provides the established prepare/restore exception-safety pattern; and
[expected.object.obs] distinguishes checked value from preconditioned element
access. Our own checked error access and nonvirtual BadResultAccess are explicit
project API decisions, not std namespace extensions.
- https://timsong-cpp.github.io/cppwp/class.union
- https://timsong-cpp.github.io/cppwp/expected.object.assign
- https://timsong-cpp.github.io/cppwp/expected.object.obs

The exact stage source migrates the CoreBase dependency closure and current
callers only. Other future modules with the previous cx::Result return
contract must migrate those actual call sites in their own stages; their
independent std::expected uses must not be globally rewritten. This is a
stage source delivery, not a claim that the entire future SDK is buildable.

The actual two-TU Native link investigation identified an unnecessary
potentially-throwing std::destroy_at call inside an otherwise noexcept active
Result destructor, which emitted host EH/terminate references for trivial
alternatives. Directly invoking the true active member destructor (including
the standard scalar pseudo-destructor) is exactly the same lifetime operation.
No arbitrary no-throw promise, exception removal or fake ABI is introduced;
cross-alternative throwing construction and rollback are unchanged. The new
production destructor will be rerun with the nontrivial lifetime tests and
actual Native cross-TU consumer before claiming the improvement.

Actual direct-member destruction rerun: both nontrivial Result lifetime and
value units passed on explicit Native internal linker, GNU C++23, and real
Hosted C++29 (6/6). The concrete active union addresses now use std::addressof
to ignore a value type's overloaded operator&. The independent Result address
fixture intentionally supplies an operator& returning null, and executes
real move construction plus both alternative transitions; actual Native
internal, GNU and Hosted all passed (3/3). After that address change both
Native internal Result lifetime and value tests reran and passed again.
